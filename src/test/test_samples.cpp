//! \file test_samples.cpp
//!
//! Regression tests that use real h17disk images captured by the imager.
//!
//! Skipped unless H17_SAMPLES points at a directory of images. Each image
//! (and any sibling .h8d/.h17raw/extracted directory it is compared to) is
//! copied into a private temp directory first; the originals are only read
//! by the copy.
//!
//! Images that differ from their stored outputs for known historical reasons
//! are listed in sample_known_differences.txt with a mismatch budget.
//!

#include "test_framework.h"
#include "test_util.h"

#include "cpm.h"
#include "disk_util.h"
#include "h17block.h"
#include "h17disk.h"
#include "hdos.h"
#include "heath_hs_decode.h"
#include "raw_sector.h"
#include "raw_track.h"
#include "sector.h"
#include "track.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <csignal>
#include <cstdlib>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace test;

#ifndef TEST_SOURCE_DIR
#define TEST_SOURCE_DIR "."
#endif

namespace
{

struct KnownDifference
{
    unsigned    maxMismatches;
    std::string reason;
};

//! (test, image basename) -> allowance
std::map<std::pair<std::string, std::string>, KnownDifference>
loadKnownDifferences()
{
    std::map<std::pair<std::string, std::string>, KnownDifference> known;
    std::ifstream in(std::string(TEST_SOURCE_DIR) + "/sample_known_differences.txt");
    std::string   line;
    std::string   groupReason;   // a comment line applies to the entries below it

    while (std::getline(in, line))
    {
        size_t      hash   = line.find('#');
        std::string reason = groupReason;
        if (hash != std::string::npos)
        {
            std::string comment = line.substr(hash + 1);
            line                = line.substr(0, hash);
            if (line.find_first_not_of(" \t") == std::string::npos)
            {
                groupReason = comment;
                continue;
            }
            reason = comment;
        }

        std::istringstream ss(line);
        std::string        testName, image;
        unsigned           count;
        if (ss >> testName >> image >> count)
        {
            known[{ testName, image }] = { count, reason };
        }
    }
    return known;
}

const KnownDifference *
findKnown(const std::string &testName, const std::string &image)
{
    static auto known = loadKnownDifferences();
    auto        it    = known.find({ testName, image });

    return (it == known.end()) ? nullptr : &it->second;
}

using SampleCheck = std::function<int(const TempDir &, const std::string &, std::string &)>;

const int abortedCheck_c = -1000;

//! Seconds one image's check may run before it is killed. A healthy image
//! takes well under a second; this only catches hangs, such as following a
//! looping chain on a damaged disk. H17_SAMPLE_TIMEOUT overrides it, 0 = none.
unsigned
sampleTimeout()
{
    const unsigned defaultTimeout_c = 30;
    const char    *env              = getenv("H17_SAMPLE_TIMEOUT");

    return (env && *env) ? (unsigned) strtoul(env, nullptr, 10) : defaultTimeout_c;
}

//! Run one image's check in a forked child so a crash or hang in the library
//! on a damaged image is reported as a failure of that image instead of
//! killing or stalling the whole run. The TempDir belongs to the parent, so it
//! is always removed.
int
runIsolated(const SampleCheck &check, const TempDir &tmp, const std::string &img, std::string &detail)
{
    int fds[2];
    if (pipe(fds) != 0)
    {
        throw std::runtime_error("pipe failed");
    }
    fflush(stdout);
    fflush(stderr);

    const unsigned timeout = sampleTimeout();

    pid_t pid = fork();
    if (pid < 0)
    {
        throw std::runtime_error("fork failed");
    }

    if (pid == 0)
    {
        // child: library output is noisy; keep it out of the test log
        close(fds[0]);
        if (!verbose())
        {
            freopen("/dev/null", "w", stdout);
        }

        // SIGALRM's default action ends the child; the parent reports it
        alarm(timeout);

        int         errors;
        std::string d;
        try
        {
            errors = check(tmp, img, d);
        }
        catch (AbortTest &)
        {
            errors = abortedCheck_c;
        }
        catch (std::exception &e)
        {
            errors = 1;
            d      = std::string("exception: ") + e.what();
        }

        std::string msg = std::to_string(errors) + "\n" + d;
        if (write(fds[1], msg.data(), msg.size()) < 0)
        {
            _exit(2);
        }
        fflush(stdout);
        _exit(0);
    }

    close(fds[1]);
    std::string msg;
    char        buf[4096];
    ssize_t     n;
    while ((n = read(fds[0], buf, sizeof(buf))) > 0)
    {
        msg.append(buf, n);
    }
    close(fds[0]);

    int status = 0;
    waitpid(pid, &status, 0);

    if (WIFSIGNALED(status) && (WTERMSIG(status) == SIGALRM))
    {
        // a hang is always a failure, whatever the image's known differences allow
        reportFailure(__FILE__, __LINE__,
                      baseName(img) + ": timed out after " + std::to_string(timeout) + " s (hang?)");
        return abortedCheck_c;
    }

    if (WIFSIGNALED(status))
    {
        detail = "crashed: signal " + std::to_string(WTERMSIG(status));
        return 1;
    }

    size_t nl = msg.find('\n');
    if (nl == std::string::npos)
    {
        detail = "check produced no result";
        return 1;
    }

    int errors = atoi(msg.substr(0, nl).c_str());
    if (errors == abortedCheck_c)
    {
        // the child's REQUIRE failure message went to its stdout
        reportFailure(__FILE__, __LINE__, baseName(img) + ": REQUIRE failed in check");
    }
    detail = msg.substr(nl + 1);
    return errors;
}

//! Drives a per-image check over the sample set and applies the allowlist.
//!
//! check() returns the number of mismatched units (sectors, files) for the
//! image, or -1 if the image doesn't apply (e.g. no sibling .h8d), and fills
//! detail with a short description of the first mismatches.
void
forEachSample(const std::string &testName,
              const SampleCheck  &check)
{
    auto images = sampleImages();
    if (images.empty())
    {
        SKIP("set H17_SAMPLES to a directory of .h17disk images");
    }

    unsigned used = 0, clean = 0, allowed = 0;

    for (auto &img : images)
    {
        TempDir     tmp;
        std::string detail;
        std::string name   = baseName(img);
        int         errors;

        if (verbose())
        {
            printf("    checking %s\n", name.c_str());
            fflush(stdout);
        }

        errors = runIsolated(check, tmp, img, detail);
        if (errors == abortedCheck_c)
        {
            // a REQUIRE inside check(), or a timeout, already reported the failure
            continue;
        }

        if (errors < 0)
        {
            continue;
        }
        used++;

        const KnownDifference *k = findKnown(testName, name);
        if (errors == 0)
        {
            clean++;
            if (k && verbose())
            {
                printf("    note: %s is listed as a known difference but now matches\n", name.c_str());
            }
        }
        else if (k && (unsigned) errors <= k->maxMismatches)
        {
            allowed++;
            if (verbose())
            {
                printf("    known: %s %d mismatch(es) -%s\n", name.c_str(), errors, k->reason.c_str());
            }
        }
        else
        {
            std::ostringstream os;
            os << name << ": " << errors << " mismatch(es)";
            if (k)
            {
                os << " (allowed " << k->maxMismatches << ")";
            }
            os << " " << detail;
            reportFailure(__FILE__, __LINE__, os.str());
        }
    }

    printf("    %u image(s) checked: %u match, %u known differences\n", used, clean, allowed);

    if (used == 0)
    {
        SKIP("no applicable sample images");
    }
}

//! compare two buffers in fixed-size chunks, returning the number that differ
int
countChunkDiffs(const std::vector<uint8_t> &a,
                const std::vector<uint8_t> &b,
                size_t                      chunk,
                std::string                &detail)
{
    std::ostringstream os;
    int                diffs = 0;
    size_t             n     = std::max(a.size(), b.size());

    if (a.size() != b.size())
    {
        os << "[size " << a.size() << " vs " << b.size() << "] ";
        diffs++;
    }
    for (size_t off = 0; off < n; off += chunk)
    {
        size_t len = std::min(chunk, n - off);
        bool   eq  = (off + len <= a.size()) && (off + len <= b.size()) &&
                     !memcmp(&a[off], &b[off], len);
        if (!eq)
        {
            if (diffs < 4)
            {
                os << "[chunk " << off / chunk << "] ";
            }
            diffs++;
        }
    }
    detail = os.str();
    return diffs;
}

//! restores the working directory on scope exit
struct ScopedChdir
{
    std::string old;

    explicit ScopedChdir(const std::string &dir)
    {
        char buf[4096];
        old = getcwd(buf, sizeof(buf)) ? buf : ".";
        if (chdir(dir.c_str()) != 0)
        {
            throw std::runtime_error("chdir failed: " + dir);
        }
    }

    ~ScopedChdir()
    {
        if (chdir(old.c_str()) != 0)
        {
            perror("chdir");
        }
    }
};

//! relative path -> contents for every regular file under dir
std::map<std::string, std::vector<uint8_t>>
readTree(const std::string &dir)
{
    std::map<std::string, std::vector<uint8_t>> files;
    std::error_code                             ec;

    for (auto it = fs::recursive_directory_iterator(dir, ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        if (it->is_regular_file() && it->path().filename() != ".DS_Store")
        {
            files[fs::relative(it->path(), dir).string()] = readFile(it->path().string());
        }
    }
    return files;
}

} // namespace


TEST(samples_replay_matches_capture)
{
    // Re-decode the last raw read of every sector with the current decode
    // code and compare it with the sector the imager stored at capture time.
    forEachSample("samples_replay_matches_capture",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string copy = copyToTemp(tmp, img);
        REQUIRE(!copy.empty());

        ReplayResult r = replayImage(copy);
        if (!r.loaded)
        {
            detail = r.error;
            return 1;
        }

        std::ostringstream os;
        int                n = 0;
        for (auto &m : r.mismatches)
        {
            if (n++ < 4)
            {
                os << "[s" << (int) m.side << " t" << (int) m.track << " #" << (int) m.sector
                   << " err " << m.storedError << "->" << m.replayError
                   << " byte " << m.firstDiffByte << "] ";
            }
        }
        detail = os.str();

        if (verbose())
        {
            printf("    %-45s %u sectors, %u raw reads, %u match\n", baseName(img).c_str(),
                   r.storedSectors, r.rawReads, r.matched);
        }
        return (int) r.mismatches.size();
    });
}


TEST(samples_robust_keeps_good_reads)
{
    // decodeHeathHardSectorRobust() must give exactly the standard result
    // for every raw read the standard decode already gets right
    forEachSample("samples_robust_keeps_good_reads",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string copy = copyToTemp(tmp, img);
        REQUIRE(!copy.empty());

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }

        auto *format = (H17DiskFormatBlock *) image.getH17Block(H17Disk::DiskFormatBlock_c);
        auto *rawBlk = (H17RawDataBlock *) image.getH17Block(H17Disk::RawDataBlock_c);
        if (!format || !rawBlk)
        {
            return -1;
        }

        int                diffs = 0;
        std::ostringstream os;
        for (size_t t = 0; t < rawBlk->getTrackCount(); t++)
        {
            RawTrack *rt = rawBlk->getRawTrack(t);
            for (size_t i = 0; i < rt->getSectorCount(); i++)
            {
                RawSector *rs = rt->getSector(i);
                if (rs->getBufSize() < HeathSectorRawBytes_c)
                {
                    continue;
                }

                uint8_t           standard[HeathSectorBytes_c], robust[HeathSectorBytes_c];
                HeathDecodeMethod how;
                int               e1 = decodeHeathHardSector(rs->getBuf(), standard, format->getSides(),
                                                             rt->getSideNumber(), rt->getTrackNumber(),
                                                             rs->getSectorNum());
                if (e1 != No_Error)
                {
                    continue;
                }
                int e2 = decodeHeathHardSectorRobust(rs->getBuf(), robust, format->getSides(),
                                                     rt->getSideNumber(), rt->getTrackNumber(),
                                                     rs->getSectorNum(), &how);
                if ((e2 != No_Error) || (how != HeathDecode_Standard) ||
                    memcmp(standard, robust, HeathSectorBytes_c))
                {
                    if (diffs++ < 4)
                    {
                        os << "[s" << (int) rt->getSideNumber() << " t" << (int) rt->getTrackNumber()
                           << " #" << (int) rs->getSectorNum() << "] ";
                    }
                }
            }
        }
        detail = os.str();
        return diffs;
    });
}


TEST(samples_reprocess_only_improves)
{
    // reprocessFile() may only turn bad stored sectors into good ones; every
    // other sector stays byte for byte the same, and the result saves and loads
    forEachSample("samples_reprocess_only_improves",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string copy  = copyToTemp(tmp, img);
        std::string saved = tmp.file("reprocessed.h17disk");
        REQUIRE(!copy.empty());

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }
        auto *data = (H17DataBlock *) image.getH17Block(H17Disk::DataBlock_c);
        if (!data || !image.getH17Block(H17Disk::RawDataBlock_c))
        {
            return -1;
        }

        struct Before
        {
            Sector              *sector;
            std::vector<uint8_t> buf;
            uint8_t              error;
        };
        std::vector<Before> before;
        for (uint8_t side = 0; side < 2; side++)
        {
            for (uint8_t track = 0; track < 80; track++)
            {
                Track *trk = data->getTrack(side, track);
                for (size_t i = 0; trk && (i < trk->getSectorCount()); i++)
                {
                    Sector *sec = trk->getSectorAt(i);
                    before.push_back({sec, std::vector<uint8_t>(sec->getBuf(), sec->getBuf() + sec->getBufSize()),
                                      sec->getErrorCode()});
                }
            }
        }
        unsigned errorsBefore = data->getErrorCount();

        int recovered = image.reprocessFile(false);
        if (recovered < 0)
        {
            detail = "reprocessFile failed";
            return 1;
        }

        int                errors  = 0;
        int                changed = 0;
        std::ostringstream os;
        for (auto &b : before)
        {
            std::vector<uint8_t> now(b.sector->getBuf(), b.sector->getBuf() + b.sector->getBufSize());
            if ((now == b.buf) && (b.sector->getErrorCode() == b.error))
            {
                continue;
            }
            changed++;
            if ((b.error == No_Error) || (b.sector->getErrorCode() != No_Error))
            {
                errors++;
                os << " sector " << (int) b.sector->getStoredSectorNum() << " changed from error "
                   << (int) b.error << " to " << (int) b.sector->getErrorCode() << ";";
            }
        }
        if (changed != recovered)
        {
            errors++;
            os << " reported " << recovered << " recovered, " << changed << " changed;";
        }

        REQUIRE(image.saveFile(saved.c_str()));
        H17Disk again;
        auto   *data2 = again.loadFile(saved.c_str()) ? (H17DataBlock *) again.getH17Block(H17Disk::DataBlock_c)
                                                      : nullptr;
        if (!data2)
        {
            errors++;
            os << " saved image does not load;";
        }
        else if (data2->getErrorCount() != errorsBefore - recovered)
        {
            errors++;
            os << " saved image has " << data2->getErrorCount() << " errors, expected "
               << errorsBefore - recovered << ";";
        }

        detail = os.str();
        return errors;
    });
}

TEST(samples_h8d_matches_stored)
{
    forEachSample("samples_h8d_matches_stored",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string storedH8d = replaceExtension(img, ".h8d");
        if (!fileExists(storedH8d))
        {
            return -1;
        }

        std::string copy     = copyToTemp(tmp, img);
        std::string h8dCopy  = copyToTemp(tmp, storedH8d);
        std::string produced = tmp.file("produced.h8d");
        REQUIRE(!copy.empty() && !h8dCopy.empty());

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }
        image.analyze();
        REQUIRE(image.saveAsH8D(produced.c_str()));

        return countChunkDiffs(readFile(produced), readFile(h8dCopy), 256, detail);
    });
}


TEST(samples_h17raw_matches_stored)
{
    forEachSample("samples_h17raw_matches_stored",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string storedRaw = replaceExtension(img, ".h17raw");
        if (!fileExists(storedRaw))
        {
            return -1;
        }

        std::string copy     = copyToTemp(tmp, img);
        std::string rawCopy  = copyToTemp(tmp, storedRaw);
        std::string produced = tmp.file("produced.h17raw");
        REQUIRE(!copy.empty() && !rawCopy.empty());

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }
        REQUIRE(image.saveAsRaw(produced.c_str()));

        return countChunkDiffs(readFile(produced), readFile(rawCopy), 320, detail);
    });
}


TEST(samples_extract_matches_stored)
{
    // Same steps as h17d_extract_files, run in a temp directory, compared
    // with the directory extracted when the disk was imaged.
    forEachSample("samples_extract_matches_stored",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string storedDir = replaceExtension(img, "");
        std::error_code ec;
        if (!fs::is_directory(storedDir, ec))
        {
            return -1;
        }

        std::string copy = copyToTemp(tmp, img);
        REQUIRE(!copy.empty());

        std::string expectedDir = tmp.file("expected");
        fs::copy(storedDir, expectedDir, fs::copy_options::recursive, ec);
        REQUIRE(!ec);

        std::string outDir = tmp.file("extracted");
        fs::create_directory(outDir);

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }
        {
            ScopedChdir cd(outDir);

            bool isCPM  = CPM::isValidImage(image);
            bool isHDOS = HDOS::isValidImage(image);

            if (H17Block *label = image.getH17Block(H17Disk::LabelBlock_c))
            {
                if (label->getDataSize() >= 2)
                {
                    std::ofstream f("disk.label", std::ios::binary);
                    f.write((const char *) label->getData(), label->getDataSize() - 1);
                }
            }
            if (isHDOS)
            {
                std::string dir = isCPM ? "hdos" : ".";
                fs::create_directory(dir);
                ScopedChdir cd2(dir);
                HDOS        hdos(&image);
                hdos.dumpInfo();
            }
            if (isCPM)
            {
                std::string dir = isHDOS ? "cpm" : ".";
                fs::create_directory(dir);
                ScopedChdir cd2(dir);
                CPM         cpm(&image);
                cpm.saveAllFiles();
            }
        }

        auto expected = readTree(expectedDir);
        auto actual   = readTree(outDir);

        // the HDOS index label was renamed after the samples were extracted
        for (auto &[name, data] : expected)
        {
            if (baseName(name) == "0_index.info")
            {
                std::string text(data.begin(), data.end());
                size_t      pos = text.find("   Serial Number: ");
                if (pos != std::string::npos)
                {
                    text.replace(pos, 17, "   Volume Number:");
                    data.assign(text.begin(), text.end());
                }
            }
        }

        std::ostringstream os;
        int                diffs = 0;
        for (auto &[name, data] : expected)
        {
            auto it = actual.find(name);
            if (it == actual.end() || it->second != data)
            {
                if (diffs++ < 4)
                {
                    os << "[" << (it == actual.end() ? "missing " : "differs ") << name << "] ";
                }
            }
        }
        for (auto &[name, data] : actual)
        {
            if (!expected.count(name))
            {
                if (diffs++ < 4)
                {
                    os << "[extra " << name << "] ";
                }
            }
        }
        detail = os.str();
        return diffs;
    });
}


TEST(samples_resave_is_identical)
{
    // load + saveFile must reproduce the original file byte for byte
    forEachSample("samples_resave_is_identical",
                  [](const TempDir &tmp, const std::string &img, std::string &detail)
    {
        std::string copy  = copyToTemp(tmp, img);
        std::string saved = tmp.file("resaved.h17disk");
        REQUIRE(!copy.empty());

        H17Disk image;
        if (!image.loadFile(copy.c_str()))
        {
            detail = "loadFile failed";
            return 1;
        }
        REQUIRE(image.saveFile(saved.c_str()));

        return countChunkDiffs(readFile(saved), readFile(copy), 4096, detail);
    });
}
