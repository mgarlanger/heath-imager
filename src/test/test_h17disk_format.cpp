//! \file test_h17disk_format.cpp
//!
//! Round-trip tests of the h17disk v1 file format, using the same write
//! sequence the imager uses, with synthetic sectors in place of the FC5025.
//!

#include "test_framework.h"
#include "test_util.h"

#include "disk_util.h"
#include "h17block.h"
#include "h17disk.h"
#include "heath_hs_decode.h"
#include "sector.h"
#include "track.h"

#include <cstring>

using namespace test;

namespace
{

//! sector contents identify their location
uint8_t
patternByte(uint8_t side, uint8_t track, uint8_t sector, int i)
{
    uint8_t v = (uint8_t) (i + side * 101 + track * 13 + sector * 29);
    return (v == PrefixSyncChar_c) ? 0x5a : v;
}

SyntheticSector
patternSector(uint8_t sides, uint8_t side, uint8_t track, uint8_t sector)
{
    SyntheticSector s;
    s.track  = (sides == 2) ? ((track << 1) | side) : track;
    s.sector = sector;
    for (int i = 0; i < 256; i++)
    {
        s.data[i] = patternByte(side, track, sector, i);
    }
    s.bitOffset = (track + sector) % 8;
    return s;
}

struct WriteOptions
{
    uint8_t sides  = 1;
    uint8_t tracks = 40;
    //! sector (side 0, track 1, sector 3) needs this many retries; the first reads are bad
    int     retries = 2;
    //! sector (side 0, track 2, sector 5) never reads, as with an FC5025 read error
    bool    readError = true;
    //! sector (side 0, track 3, sector 7): every read has a late data block, which
    //! only decodeHeathHardSectorRobust() decodes; stored with the standard error
    bool    lateData = false;
    //! sector (side 0, track 4, sector 2): every read has a bad data checksum
    bool    badForever = false;
};

//! write an image the way heathimager.cpp does, returning the path
std::string
writeImage(const TempDir &dir, const std::string &name, const WriteOptions &opt)
{
    std::string path = dir.file(name);
    H17Disk     image;

    REQUIRE(image.openForWrite(path.c_str()));
    image.writeHeader();
    image.setSides(opt.sides);
    image.setTracks(opt.tracks);
    image.writeDiskFormatBlock();
    image.setWPParameter(false);
    image.setDistributionParameter(H17Disk::DistUnknown);
    image.setTrackDataParameter(H17Disk::TrackDataCapturedOnFC5025);
    image.writeParameters();

    const char label[] = "TEST LABEL";
    image.writeLabel((unsigned char *) label, sizeof(label));

    image.startData();
    for (uint8_t track = 0; track < opt.tracks; track++)
    {
        for (uint8_t side = 0; side < opt.sides; side++)
        {
            image.startTrack(side, track);
            for (uint8_t sector = 0; sector < 10; sector++)
            {
                bool isReadError = opt.readError && side == 0 && track == 2 && sector == 5;
                if (isReadError)
                {
                    image.addSector(sector, Err_ReadError, nullptr, 0);
                    continue;
                }

                bool isLate = opt.lateData && side == 0 && track == 3 && sector == 7;
                bool isBad  = opt.badForever && side == 0 && track == 4 && sector == 2;
                int attempts = (side == 0 && track == 1 && sector == 3) ? opt.retries + 1 : 1;
                if (isLate || isBad)
                {
                    attempts = 3;
                }
                uint8_t out[HeathSectorBytes_c];
                int     err = No_Error;

                for (int a = 0; a < attempts; a++)
                {
                    SyntheticSector s = patternSector(opt.sides, side, track, sector);
                    s.corruptDataChecksum = isBad || (!isLate && (a < attempts - 1));
                    if (isLate)
                    {
                        // a stale sync and junk ahead of the real data block
                        s.lateDataPrefix = { PrefixSyncChar_c, 0x55, 0x12, 0x9a, 0x33, 0x47,
                                             0xc1, 0x08, 0x6e, 0x21, 0x00, 0x00 };
                    }

                    std::vector<uint8_t> raw = encodeRawSector(s);
                    image.addRawSector(sector, raw.data(), raw.size());
                    err = decodeHeathHardSector(raw.data(), out, opt.sides, side, track, sector);
                }
                CHECK_EQ(err == No_Error, !isLate && !isBad);
                image.addSector(sector, err, out, sizeof(out));
            }
            image.endTrack();
        }
    }
    image.endDataBlock();
    image.writeRawDataBlock();
    image.closeFile();

    return path;
}

} // namespace


TEST(format_write_then_load)
{
    TempDir      dir;
    WriteOptions opt;
    std::string  path = writeImage(dir, "synthetic.h17disk", opt);

    H17Disk image;
    REQUIRE(image.loadFile(path.c_str()));

    auto *format = (H17DiskFormatBlock *) image.getH17Block(H17Disk::DiskFormatBlock_c);
    auto *data   = (H17DataBlock *)       image.getH17Block(H17Disk::DataBlock_c);
    auto *label  = image.getH17Block(H17Disk::LabelBlock_c);
    REQUIRE(format && data && label);

    CHECK_EQ(format->getSides(), 1);
    CHECK_EQ(format->getTracks(), 40);
    CHECK(!strcmp((const char *) label->getData(), "TEST LABEL"));

    // every good sector carries its pattern; the read-error sector is empty
    for (uint8_t track = 0; track < 40; track++)
    {
        for (uint8_t sector = 0; sector < 10; sector++)
        {
            Track *trk = data->getTrack(0, track);
            REQUIRE(trk);
            REQUIRE(trk->getSectorCount() == 10);
            Sector *sec = trk->getSectorAt(sector);
            CHECK_EQ(sec->getStoredSectorNum(), sector);

            if (track == 2 && sector == 5)
            {
                CHECK_EQ(sec->getErrorCode(), Err_ReadError);
                CHECK_EQ(sec->getBufSize(), 0);
                continue;
            }

            CHECK_EQ(sec->getErrorCode(), No_Error);
            CHECK_EQ(sec->getBufSize(), HeathSectorBytes_c);
            const uint8_t *d = sec->getSectorData();
            bool same = true;
            for (int i = 0; i < 256; i++)
            {
                same &= (d[i] == patternByte(0, track, sector, i));
            }
            CHECK_MSG(same, "track " << (int) track << " sector " << (int) sector);
        }
    }
}

TEST(format_raw_reads_replay)
{
    TempDir      dir;
    WriteOptions opt;
    std::string  path = writeImage(dir, "synthetic.h17disk", opt);

    ReplayResult r = replayImage(path);
    REQUIRE(r.loaded);

    CHECK_EQ(r.storedSectors, 400u);
    CHECK_EQ(r.noRaw, 1u);                         // the read-error sector
    CHECK_EQ(r.rawReads, 399u + opt.retries);      // retries keep every raw read
    CHECK_EQ(r.replayed, 399u);
    CHECK_EQ(r.matched, 399u);
    CHECK(r.mismatches.empty());
}

TEST(format_double_sided_raw_placement)
{
    // raw reads for each side must land in that side's raw track
    TempDir      dir;
    WriteOptions opt;
    opt.sides     = 2;
    opt.tracks    = 80;
    opt.readError = false;
    std::string path = writeImage(dir, "ds.h17disk", opt);

    ReplayResult r = replayImage(path);
    REQUIRE(r.loaded);
    CHECK_EQ(r.sides, 2);
    CHECK_EQ(r.tracks, 80);
    CHECK_EQ(r.storedSectors, 1600u);
    CHECK_EQ(r.matched, 1600u);
    CHECK_EQ(r.replayGood, 1600u);
}

TEST(format_h8d_export)
{
    TempDir      dir;
    WriteOptions opt;
    std::string  path = writeImage(dir, "synthetic.h17disk", opt);

    H17Disk image;
    REQUIRE(image.loadFile(path.c_str()));
    image.analyze();

    std::string h8d = dir.file("synthetic.h8d");
    REQUIRE(image.saveAsH8D(h8d.c_str()));

    std::vector<uint8_t> bytes = readFile(h8d);
    REQUIRE(bytes.size() == 40u * 10 * 256);

    for (uint8_t track = 0; track < 40; track++)
    {
        for (uint8_t sector = 0; sector < 10; sector++)
        {
            const uint8_t *d    = &bytes[(track * 10 + sector) * 256];
            bool           same = true;
            for (int i = 0; i < 256; i++)
            {
                uint8_t expected = (track == 2 && sector == 5) ? 0 : patternByte(0, track, sector, i);
                same &= (d[i] == expected);
            }
            CHECK_MSG(same, "h8d track " << (int) track << " sector " << (int) sector);
        }
    }
}

TEST(format_save_reload_is_identical)
{
    TempDir      dir;
    WriteOptions opt;
    std::string  path = writeImage(dir, "a.h17disk", opt);

    H17Disk image;
    REQUIRE(image.loadFile(path.c_str()));
    std::string copy = dir.file("b.h17disk");
    REQUIRE(image.saveFile(copy.c_str()));

    CHECK(readFile(path) == readFile(copy));
}

TEST(reprocess_recovers_only_bad_sectors)
{
    TempDir      dir;
    WriteOptions opt;
    opt.lateData   = true;
    opt.badForever = true;
    std::string  path = writeImage(dir, "bad.h17disk", opt);

    H17Disk image;
    REQUIRE(image.loadFile(path.c_str()));
    auto *data = (H17DataBlock *) image.getH17Block(H17Disk::DataBlock_c);
    REQUIRE(data);

    Sector *late = data->getTrack(0, 3)->getStoredSector(7);
    Sector *bad  = data->getTrack(0, 4)->getStoredSector(2);
    REQUIRE(late && bad);
    CHECK(late->getErrorCode() != No_Error);
    CHECK_EQ(bad->getErrorCode(), Err_InvalidDataChecksum);

    // every other sector before reprocessing, to check nothing else changes
    std::vector<std::vector<uint8_t>> before;
    for (uint8_t track = 0; track < 40; track++)
    {
        for (uint8_t sector = 0; sector < 10; sector++)
        {
            Sector *sec = data->getTrack(0, track)->getStoredSector(sector);
            before.emplace_back(sec->getBuf(), sec->getBuf() + sec->getBufSize());
            before.back().push_back(sec->getErrorCode());
        }
    }

    CHECK_EQ(image.reprocessFile(false), 1);

    CHECK_EQ(late->getErrorCode(), No_Error);
    CHECK_EQ(late->getBufSize(), HeathSectorBytes_c);
    const uint8_t *d = late->getSectorData();
    bool same = true;
    for (int i = 0; i < 256; i++)
    {
        same &= (d[i] == patternByte(0, 3, 7, i));
    }
    CHECK(same);

    CHECK_EQ(bad->getErrorCode(), Err_InvalidDataChecksum);
    CHECK_EQ(data->getTrack(0, 2)->getStoredSector(5)->getErrorCode(), Err_ReadError);

    size_t idx = 0;
    for (uint8_t track = 0; track < 40; track++)
    {
        for (uint8_t sector = 0; sector < 10; sector++, idx++)
        {
            if (track == 3 && sector == 7)
            {
                continue;
            }
            Sector *sec = data->getTrack(0, track)->getStoredSector(sector);
            std::vector<uint8_t> now(sec->getBuf(), sec->getBuf() + sec->getBufSize());
            now.push_back(sec->getErrorCode());
            CHECK_MSG(now == before[idx], "track " << (int) track << " sector " << (int) sector);
        }
    }

    // saved and loaded again, the recovered sector stays good
    std::string saved = dir.file("fixed.h17disk");
    REQUIRE(image.saveFile(saved.c_str()));

    H17Disk again;
    REQUIRE(again.loadFile(saved.c_str()));
    auto *data2 = (H17DataBlock *) again.getH17Block(H17Disk::DataBlock_c);
    REQUIRE(data2);
    CHECK_EQ(data2->getTrack(0, 3)->getStoredSector(7)->getErrorCode(), No_Error);
    CHECK_EQ(data2->getErrorCount(), 2);    // the read error and the bad checksum
    CHECK_EQ(again.reprocessFile(false), 0);
}

TEST(reprocess_leaves_good_image_unchanged)
{
    TempDir      dir;
    WriteOptions opt;
    std::string  path = writeImage(dir, "good.h17disk", opt);

    H17Disk image;
    REQUIRE(image.loadFile(path.c_str()));
    CHECK_EQ(image.reprocessFile(false), 0);

    std::string saved = dir.file("same.h17disk");
    REQUIRE(image.saveFile(saved.c_str()));
    CHECK(readFile(path) == readFile(saved));
}

TEST(reprocess_needs_raw_data)
{
    H17Disk image;
    CHECK_EQ(image.reprocessFile(false), -1);
}

TEST(format_will_not_overwrite)
{
    TempDir     dir;
    std::string path = dir.file("exists.h17disk");
    {
        std::ofstream f(path);
        f << "x";
    }

    H17Disk image;
    CHECK(!image.openForWrite(path.c_str()));
    CHECK(readFile(path).size() == 1);
}

//! write a v1 header followed by one block holding the given contents
static std::string
writeSingleBlockImage(const TempDir &dir, const std::string &name,
                      uint8_t blockId, const std::vector<uint8_t> &contents)
{
    std::string path = dir.file(name);
    std::ofstream f(path, std::ios::binary);

    const uint8_t header[] = { 'H', '1', '7', 'D', 1, 0, 0 };
    f.write((const char *) header, sizeof(header));

    uint32_t size = contents.size();
    const uint8_t blockHeader[] = { blockId, 0,
                                    (uint8_t) (size >> 24), (uint8_t) (size >> 16),
                                    (uint8_t) (size >>  8), (uint8_t) size };
    f.write((const char *) blockHeader, sizeof(blockHeader));
    f.write((const char *) contents.data(), contents.size());

    return path;
}

TEST(format_rejects_oversized_subblocks)
{
    // regression: sub-block lengths were trusted, so these read past the
    // end of the block and advanced by uninitialized lengths
    TempDir dir;

    struct Case { const char *name; uint8_t blockId; std::vector<uint8_t> contents; };
    const std::vector<Case> cases = {
        // raw track claims 255 bytes in an 8-byte block
        { "raw_track", H17Disk::RawDataBlock_c,
          { H17Disk::RawTrackDataId, 0, 0, 0, 0, 0, 255, 0x00 } },
        // raw sector claims more than its raw track holds
        { "raw_sector", H17Disk::RawDataBlock_c,
          { H17Disk::RawTrackDataId, 0, 0, 0, 0, 0, 4,
            H17Disk::RawSectorDataId, 0, 0x01, 0x00 } },
        // track claims 0xffff bytes
        { "track", H17Disk::DataBlock_c,
          { H17Disk::TrackDataId, 0, 0, 0xff, 0xff, 0x00 } },
        // sector claims more than its track holds
        { "sector", H17Disk::DataBlock_c,
          { H17Disk::TrackDataId, 0, 0, 0, 5,
            H17Disk::SectorDataId, 0, 0, 0x01, 0x00 } },
        // unexpected sub-block id
        { "bad_id", H17Disk::DataBlock_c,
          { H17Disk::TrackDataId, 0, 0, 0, 5, 0x00, 0, 0, 0, 0 } },
        // truncated track header
        { "short", H17Disk::DataBlock_c, { H17Disk::TrackDataId, 0 } },
    };

    for (const Case &c : cases)
    {
        std::string path = writeSingleBlockImage(dir, std::string(c.name) + ".h17disk",
                                                 c.blockId, c.contents);
        H17Disk image;
        CHECK_MSG(!image.loadFile(path.c_str()), c.name);
    }
}

TEST(format_rejects_garbage)
{
    TempDir     dir;
    std::string path = dir.file("junk.h17disk");
    {
        std::ofstream f(path, std::ios::binary);
        for (int i = 0; i < 1000; i++)
        {
            f.put((char) (i * 31));
        }
    }

    H17Disk image;
    CHECK(!image.loadFile(path.c_str()));
}
