//! \file test_util.cpp
//!
//! Helpers shared by the tests.
//!

#include "test_util.h"

#include "disk_util.h"
#include "h17block.h"
#include "h17disk.h"
#include "heath_hs_decode.h"
#include "raw_sector.h"
#include "raw_track.h"
#include "sector.h"
#include "track.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <unistd.h>

namespace fs = std::filesystem;

namespace test
{

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

TempDir::TempDir()
{
    std::string tmpl = (fs::temp_directory_path() / "h17test.XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');

    if (!mkdtemp(buf.data()))
    {
        throw std::runtime_error("mkdtemp failed for " + tmpl);
    }
    path_m = buf.data();
}


TempDir::~TempDir()
{
    const char *keep = getenv("H17_KEEP_TEMP");

    if (keep && *keep && strcmp(keep, "0"))
    {
        printf("    (kept temp dir %s)\n", path_m.c_str());
        return;
    }

    std::error_code ec;
    fs::remove_all(path_m, ec);
}


bool
copyFile(const std::string &from, const std::string &to)
{
    std::error_code ec;
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);

    if (!ec)
    {
        // the copy may inherit a read-only mode; make sure the test owns it
        fs::permissions(to, fs::perms::owner_read | fs::perms::owner_write,
                        fs::perm_options::add, ec);
    }
    return !ec;
}


std::vector<uint8_t>
readFile(const std::string &name)
{
    std::ifstream in(name, std::ios::binary);

    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());
}


bool
fileExists(const std::string &name)
{
    std::error_code ec;
    return fs::is_regular_file(name, ec);
}


std::string
baseName(const std::string &path)
{
    return fs::path(path).filename().string();
}


std::string
replaceExtension(const std::string &path, const std::string &ext)
{
    return fs::path(path).replace_extension(ext).string();
}


std::string
copyToTemp(const TempDir &dir, const std::string &sample)
{
    std::string dest = dir.file(baseName(sample));

    return copyFile(sample, dest) ? dest : std::string();
}


std::string
sampleDir()
{
    const char *dir = getenv("H17_SAMPLES");

    if (!dir || !*dir)
    {
        return "";
    }

    std::error_code ec;
    return fs::is_directory(dir, ec) ? std::string(dir) : std::string();
}


std::vector<std::string>
sampleImages(int limit)
{
    std::vector<std::string> all;
    std::string              dir = sampleDir();

    if (dir.empty())
    {
        return all;
    }

    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        if (it->is_regular_file() && it->path().extension() == ".h17disk")
        {
            all.push_back(it->path().string());
        }
    }
    std::sort(all.begin(), all.end());

    if (limit < 0)
    {
        const char *env = getenv("H17_SAMPLE_LIMIT");
        limit = (env && *env) ? atoi(env) : 12;
    }

    if ((limit <= 0) || ((size_t) limit >= all.size()))
    {
        return all;
    }

    // evenly spaced subset, deterministic
    std::vector<std::string> subset;
    for (int i = 0; i < limit; i++)
    {
        subset.push_back(all[(size_t) i * all.size() / limit]);
    }
    return subset;
}


// ---------------------------------------------------------------------------
// Synthetic sectors
// ---------------------------------------------------------------------------

std::vector<uint8_t>
fmEncodeBits(const std::vector<bool> &bits, size_t rawBytes, bool oddPhase,
             int extraBeforeData, int extraBeforeClock)
{
    std::vector<uint8_t> raw(rawBytes, 0);
    size_t               cell = 0;

    auto put = [&](bool v)
    {
        if (cell < rawBytes * 8)
        {
            if (v)
            {
                raw[cell / 8] |= (0x80 >> (cell % 8));
            }
            cell++;
        }
    };

    if (oddPhase)
    {
        // begin mid bit-cell: emit only the data half of a leading zero bit
        put(false);
    }

    for (size_t i = 0; i < bits.size(); i++)
    {
        if ((int) i == extraBeforeClock)
        {
            put(false);
        }
        put(true);      // clock
        if ((int) i == extraBeforeData)
        {
            put(false);
        }
        put(bits[i]);   // data
    }

    // pad with encoded zeros (clock only)
    while (cell < rawBytes * 8)
    {
        put(true);
        put(false);
    }

    return raw;
}


std::vector<uint8_t>
encodeRawSector(const SyntheticSector &s)
{
    std::vector<uint8_t> bytes(s.prefix);

    bytes.insert(bytes.end(), s.leadingGap, 0x00);

    // header
    uint8_t hcs = 0;
    hcs = updateChecksum(hcs, s.volume);
    hcs = updateChecksum(hcs, s.track);
    hcs = updateChecksum(hcs, s.sector);
    if (s.corruptHeaderChecksum)
    {
        hcs ^= 0x01;
    }
    bytes.push_back(s.omitHeaderSync ? 0x00 : PrefixSyncChar_c);
    bytes.push_back(s.volume);
    bytes.push_back(s.track);
    bytes.push_back(s.sector);
    bytes.push_back(hcs);

    bytes.insert(bytes.end(), s.headerGap, 0x00);
    bytes.insert(bytes.end(), s.lateDataPrefix.begin(), s.lateDataPrefix.end());

    // data
    uint8_t dcs = 0;
    bytes.push_back(s.omitDataSync ? 0x00 : PrefixSyncChar_c);
    const int dataBit = s.bitOffset + bytes.size() * 8;    // first data bit, in the bit stream
    for (int i = 0; i < 256; i++)
    {
        bytes.push_back(s.data[i]);
        dcs = updateChecksum(dcs, s.data[i]);
    }
    if (s.corruptDataChecksum)
    {
        dcs ^= 0x80;
    }
    bytes.push_back(dcs);

    bytes.insert(bytes.end(), s.suffix.begin(), s.suffix.end());

    // H17 serial data goes out least-significant bit first
    std::vector<bool> bits(s.bitOffset, false);
    for (uint8_t b : bytes)
    {
        for (int i = 0; i < 8; i++)
        {
            bits.push_back((b >> i) & 1);
        }
    }

    return fmEncodeBits(bits, HeathSectorRawBytes_c, s.oddPhase,
                        (s.extraCellBeforeDataCell < 0) ? -1 : dataBit + s.extraCellBeforeDataCell,
                        (s.extraCellBeforeClockCell < 0) ? -1 : dataBit + s.extraCellBeforeClockCell);
}


// ---------------------------------------------------------------------------
// Replay
// ---------------------------------------------------------------------------

ReplayResult
replayImage(const std::string &h17diskPath)
{
    ReplayResult r;
    H17Disk      image;

    if (!image.loadFile(h17diskPath.c_str()))
    {
        r.error = "loadFile failed";
        return r;
    }

    auto *format = (H17DiskFormatBlock *) image.getH17Block(H17Disk::DiskFormatBlock_c);
    auto *data   = (H17DataBlock *)       image.getH17Block(H17Disk::DataBlock_c);
    auto *rawBlk = (H17RawDataBlock *)    image.getH17Block(H17Disk::RawDataBlock_c);

    if (!format || !data)
    {
        r.error = "missing disk format or data block";
        return r;
    }
    if (!rawBlk)
    {
        r.error = "no raw data block";
        return r;
    }

    r.loaded = true;
    r.sides  = format->getSides();
    r.tracks = format->getTracks();

    // index raw reads by (side, track, sector), in read order
    std::map<uint32_t, std::vector<RawSector *>> raws;
    for (size_t t = 0; t < rawBlk->getTrackCount(); t++)
    {
        RawTrack *rt = rawBlk->getRawTrack(t);
        for (size_t i = 0; i < rt->getSectorCount(); i++)
        {
            RawSector *rs  = rt->getSector(i);
            uint32_t   key = (rt->getSideNumber() << 16) | (rt->getTrackNumber() << 8) |
                             rs->getSectorNum();
            raws[key].push_back(rs);
            r.rawReads++;
        }
    }

    for (uint8_t side = 0; side < r.sides; side++)
    {
        for (uint8_t track = 0; track < r.tracks; track++)
        {
            Track *trk = data->getTrack(side, track);
            if (!trk)
            {
                continue;
            }

            for (size_t i = 0; i < trk->getSectorCount(); i++)
            {
                Sector  *sec    = trk->getSectorAt(i);
                uint8_t  secNum = sec->getStoredSectorNum();
                uint32_t key    = (side << 16) | (track << 8) | secNum;

                r.storedSectors++;
                if (sec->getErrorCode() == No_Error)
                {
                    r.storedGood++;
                }

                auto it = raws.find(key);
                if (it == raws.end() || it->second.empty())
                {
                    r.noRaw++;
                    continue;
                }

                // any raw read decode cleanly?
                for (RawSector *rs : it->second)
                {
                    uint8_t tmp[HeathSectorBytes_c];
                    if (rs->getBufSize() >= HeathSectorRawBytes_c &&
                        decodeHeathHardSector(rs->getBuf(), tmp, r.sides, side, track, secNum) == No_Error)
                    {
                        r.replayGoodAny++;
                        break;
                    }
                }

                // the stored sector is the result of the last read attempt
                RawSector *last = it->second.back();
                if (last->getBufSize() < HeathSectorRawBytes_c)
                {
                    r.noRaw++;
                    continue;
                }

                uint8_t out[HeathSectorBytes_c];
                int     err = decodeHeathHardSector(last->getBuf(), out, r.sides, side, track, secNum);

                r.replayed++;
                if (err == No_Error)
                {
                    r.replayGood++;
                }

                // The final byte is not compared: images captured before the
                // alignSector() bounds fix filled it from one byte past the end
                // of the decode buffer, so its stored value is arbitrary.
                int firstDiff = -1;
                if (sec->getBufSize() != HeathSectorBytes_c)
                {
                    firstDiff = 0;
                }
                else
                {
                    for (int b = 0; b < HeathSectorBytes_c - 1; b++)
                    {
                        if (sec->getBuf()[b] != out[b])
                        {
                            firstDiff = b;
                            break;
                        }
                    }
                }

                if (firstDiff < 0 && err == sec->getErrorCode())
                {
                    r.matched++;
                }
                else
                {
                    r.mismatches.push_back({ side, track, secNum, sec->getErrorCode(), err, firstDiff });
                }
            }
        }
    }

    return r;
}

} // namespace test
