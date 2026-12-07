//! \file test_util.h
//!
//! Helpers shared by the tests: temp directories, sample image discovery,
//! synthetic sector generation, and replay of raw reads stored in h17disk images.
//!
//! Sample images are never opened in place. copyToTemp() copies each one into a
//! private temp directory first, and all reads and writes use that copy.
//!

#ifndef __TEST_UTIL_H__
#define __TEST_UTIL_H__

#include <cstdint>
#include <string>
#include <vector>

class H17Disk;

namespace test
{

//! Creates a unique temporary directory, and removes it (recursively) when destroyed.
//! Set H17_KEEP_TEMP=1 to keep it for inspection.
class TempDir
{
public:
    TempDir();
    ~TempDir();

    const std::string &path() const { return path_m; }
    std::string        file(const std::string &name) const { return path_m + "/" + name; }

private:
    std::string path_m;
};

bool                 copyFile(const std::string &from, const std::string &to);
std::vector<uint8_t> readFile(const std::string &name);
bool                 fileExists(const std::string &name);
std::string          baseName(const std::string &path);
std::string          replaceExtension(const std::string &path, const std::string &ext);

//! copy a sample file into dir, returning the path of the copy ("" on failure)
std::string copyToTemp(const TempDir &dir, const std::string &sample);

//! Sample image directory from H17_SAMPLES, or "" if unset or missing.
std::string sampleDir();

//! All *.h17disk files under sampleDir(), sorted.  If limit > 0, returns an
//! evenly spaced subset of that many images so a quick run still covers the
//! whole collection.  limit < 0 means use H17_SAMPLE_LIMIT (default 12, 0 = all).
std::vector<std::string> sampleImages(int limit = -1);


// ---------------------------------------------------------------------------
// Synthetic sectors
// ---------------------------------------------------------------------------

//! Logical layout of a synthetic sector before encoding.
struct SyntheticSector
{
    uint8_t  volume       = 0;
    uint8_t  track        = 0;
    uint8_t  sector       = 0;
    uint8_t  data[256]    = {};

    std::vector<uint8_t> prefix;    //!< bytes ahead of the leading gap (e.g. noise after the hole)
    uint16_t leadingGap   = 16;     //!< zero bytes before the header sync
    uint16_t headerGap    = 10;     //!< zero bytes between header and data sync
    std::vector<uint8_t> suffix;    //!< bytes right after the data checksum (e.g. write-gate noise)
    std::vector<uint8_t> lateDataPrefix; //!< bytes between the header gap and the data sync, e.g. a
                                         //!< stale sync and junk left by an earlier write

    //! FM cell faults, as data bit indexes into the data block (LSB first per
    //! byte, as the bits are sent); -1 for none
    int      extraCellBeforeDataCell  = -1;  //!< a 0 cell between this bit's clock and data cells
    int      extraCellBeforeClockCell = -1;  //!< a 0 cell just before this bit's clock cell
    unsigned bitOffset    = 0;      //!< extra zero data bits before everything (0-7)
    bool     oddPhase     = false;  //!< start the raw stream on a data cell instead of a clock cell

    bool     corruptHeaderChecksum = false;
    bool     corruptDataChecksum   = false;
    bool     omitHeaderSync        = false;
    bool     omitDataSync          = false;
};

//! Build the 700-byte raw FM buffer the FC5025 would return for this sector.
std::vector<uint8_t> encodeRawSector(const SyntheticSector &s);

//! FM-encode a sequence of data bits (MSB-first packing, clock cell first).
//! extraBeforeData / extraBeforeClock insert a spurious 0 cell before that
//! bit's data or clock cell (-1 for none).
std::vector<uint8_t> fmEncodeBits(const std::vector<bool> &bits, size_t rawBytes, bool oddPhase = false,
                                  int extraBeforeData = -1, int extraBeforeClock = -1);


// ---------------------------------------------------------------------------
// Replay of stored raw reads
// ---------------------------------------------------------------------------

struct ReplayMismatch
{
    uint8_t side;
    uint8_t track;
    uint8_t sector;
    int     storedError;
    int     replayError;
    int     firstDiffByte;  //!< -1 if bytes match
};

struct ReplayResult
{
    bool        loaded          = false;
    uint8_t     sides           = 0;
    uint8_t     tracks          = 0;
    unsigned    storedSectors   = 0;   //!< sectors in the data block
    unsigned    rawReads        = 0;   //!< total raw reads (includes retries)
    unsigned    replayed        = 0;   //!< sectors with a raw read that were replayed
    unsigned    noRaw           = 0;   //!< sectors with no raw read (read error)
    unsigned    matched         = 0;   //!< replay reproduced stored bytes and error code
    unsigned    storedGood      = 0;   //!< stored sectors with error 0
    unsigned    replayGood      = 0;   //!< replays of the last read with error 0
    unsigned    replayGoodAny   = 0;   //!< sectors where any stored raw read decodes with no error
    std::vector<ReplayMismatch> mismatches;
    std::string error;
};

//! Load an h17disk image (already copied to a temp dir) and re-decode the last
//! raw read of every sector with the current decode code, comparing against the
//! processed sector the imager stored at capture time.
ReplayResult replayImage(const std::string &h17diskPath);

} // namespace test

#endif
