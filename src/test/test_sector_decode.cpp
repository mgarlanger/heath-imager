//! \file test_sector_decode.cpp
//!
//! Tests the full hardware-independent sector pipeline
//! (FM decode, sync alignment, header and data validation) on synthetic sectors.
//!

#include "test_framework.h"
#include "test_util.h"

#include "disk_util.h"
#include "heath_hs_decode.h"

#include <cstring>

using namespace test;

static SyntheticSector
makeSector(uint8_t track, uint8_t sector, uint8_t seed = 0)
{
    SyntheticSector s;
    s.volume = 0;
    s.track  = track;
    s.sector = sector;
    for (int i = 0; i < 256; i++)
    {
        // avoid 0xfd so a missing data sync can't be found inside the data
        uint8_t v = (uint8_t) (i * 7 + seed);
        s.data[i] = (v == PrefixSyncChar_c) ? 0 : v;
    }
    return s;
}

static int
decode(const SyntheticSector &s, uint8_t *out, uint8_t sides = 1, uint8_t side = 0,
       int track = -1, int sector = -1)
{
    std::vector<uint8_t> raw = encodeRawSector(s);

    return decodeHeathHardSector(raw.data(), out, sides, side,
                                 track < 0 ? s.track : track,
                                 sector < 0 ? s.sector : sector);
}

TEST(sector_decodes_at_every_bit_offset)
{
    for (unsigned offset = 0; offset < 8; offset++)
    {
        for (bool odd : { false, true })
        {
            SyntheticSector s = makeSector(12, 3, offset);
            s.bitOffset = offset;
            s.oddPhase  = odd;

            uint8_t out[HeathSectorBytes_c];
            int     err = decode(s, out);

            CHECK_MSG(err == No_Error, "offset " << offset << " odd " << odd << " err " << err);

            // output stays byte aligned with the input: the header sync lands
            // on the byte where its first bit was (bit delay / 8 bytes later)
            unsigned headSync = s.leadingGap + (offset + (odd ? 1 : 0)) / 8;
            CHECK_MSG(out[headSync] == PrefixSyncChar_c, "offset " << offset << " odd " << odd);
            CHECK_EQ(out[headSync + 2], 12);
            CHECK_EQ(out[headSync + 3], 3);

            unsigned dataSync = headSync + 5 + s.headerGap;
            CHECK_EQ(out[dataSync], PrefixSyncChar_c);
            bool same = true;
            for (int i = 0; i < 256; i++)
            {
                same &= (out[dataSync + 1 + i] == s.data[i]);
            }
            CHECK_MSG(same, "data mismatch at offset " << offset << " odd " << odd);
        }
    }
}

TEST(sector_output_leading_bytes_are_zero)
{
    // regression: alignSector once inserted 5 extra bytes ahead of the
    // header, shifting the whole sector and truncating its tail.
    SyntheticSector s = makeSector(0, 0);
    s.leadingGap = 11;

    uint8_t out[HeathSectorBytes_c];
    REQUIRE(decode(s, out) == No_Error);

    for (unsigned i = 0; i < s.leadingGap; i++)
    {
        CHECK_EQ(out[i], 0);
    }
    CHECK_EQ(out[s.leadingGap], PrefixSyncChar_c);
}

TEST(sector_early_sync_gets_five_leading_zeros)
{
    // a header sync in the first 5 input bytes is still found (as long as a
    // zero byte precedes it), and the output is moved later just enough to
    // put 5 zeros ahead of it.
    for (uint16_t lead = 1; lead < 5; lead++)
    {
        SyntheticSector s = makeSector(7, 2, lead);
        s.leadingGap = lead;

        uint8_t out[HeathSectorBytes_c];
        int     err = decode(s, out);
        CHECK_MSG(err == No_Error, "lead " << lead << " err " << err);

        for (unsigned i = 0; i < 5; i++)
        {
            CHECK_MSG(out[i] == 0, "lead " << lead << " byte " << i);
        }
        CHECK_MSG(out[5] == PrefixSyncChar_c, "lead " << lead);
        CHECK_EQ(out[5 + 2], 7);
        CHECK_EQ(out[5 + 3], 2);

        unsigned dataSync = 5 + 5 + s.headerGap;
        CHECK_EQ(out[dataSync], PrefixSyncChar_c);
        bool same = true;
        for (int i = 0; i < 256; i++)
        {
            same &= (out[dataSync + 1 + i] == s.data[i]);
        }
        CHECK_MSG(same, "data mismatch at lead " << lead);
    }
}

TEST(sector_sync_needs_preceding_zero_byte)
{
    // a sync pattern at the very start of the read, or right after noise,
    // is not a header sync; the real one after the zero gap is used.
    const std::vector<std::vector<uint8_t>> junk = {
        { PrefixSyncChar_c },              // sync at byte 0, nothing before it
        { 0x37, PrefixSyncChar_c },        // sync after a non-zero byte
        { 0x2f, 0xc0 },                    // noise seen in real captures
    };

    for (size_t j = 0; j < junk.size(); j++)
    {
        SyntheticSector s = makeSector(7, 9);
        s.prefix     = junk[j];
        s.leadingGap = 11;

        uint8_t out[HeathSectorBytes_c];
        int     err = decode(s, out);
        CHECK_MSG(err == No_Error, "junk " << j << " err " << err);

        unsigned headSync = s.prefix.size() + s.leadingGap;
        CHECK_MSG(out[headSync] == PrefixSyncChar_c, "junk " << j);
        for (unsigned i = 0; i < headSync; i++)
        {
            CHECK_MSG(out[i] == 0, "junk " << j << " byte " << i);
        }
    }

    // a sync in byte 0 can't be confirmed, so the sector is not decoded
    SyntheticSector s = makeSector(7, 9);
    s.leadingGap = 0;
    uint8_t out[HeathSectorBytes_c];
    CHECK(decode(s, out) != No_Error);
}

TEST(sector_sync_after_data_keeps_checksum)
{
    // regression: a sync pattern in the byte right after the data checksum
    // was treated as the next header sync, and zeroing the gap byte before
    // it overwrote the checksum
    for (unsigned offset = 0; offset < 8; offset++)
    {
        SyntheticSector s = makeSector(4, 6, offset);
        s.bitOffset = offset;
        s.suffix    = { PrefixSyncChar_c };

        uint8_t out[HeathSectorBytes_c];
        int     err = decode(s, out);
        CHECK_MSG(err == No_Error, "offset " << offset << " err " << err);
    }
}

TEST(sector_varied_gaps)
{
    // processSector() only accepts a header sync in output bytes 5..56
    for (uint16_t lead : { 1, 2, 4, 5, 10, 30, 51 })
    {
        for (uint16_t gap : { 2, 8, 20 })
        {
            SyntheticSector s = makeSector(1, 9);
            s.leadingGap = lead;
            s.headerGap  = gap;

            uint8_t out[HeathSectorBytes_c];
            CHECK_MSG(decode(s, out) == No_Error, "lead " << lead << " gap " << gap);
        }
    }
}

TEST(sector_double_sided_track_numbering)
{
    // on double-sided disks the header track is (track << 1) | side
    SyntheticSector s = makeSector((5 << 1) | 1, 4);
    uint8_t         out[HeathSectorBytes_c];

    CHECK_EQ(decode(s, out, 2, 1, 5), No_Error);
    CHECK_EQ(decode(s, out, 2, 0, 5), Err_WrongTrack);
    CHECK_EQ(decode(s, out, 1, 0, 5), Err_WrongTrack);
}

TEST(sector_wrong_track)
{
    SyntheticSector s = makeSector(7, 0);
    uint8_t         out[HeathSectorBytes_c];

    CHECK_EQ(decode(s, out, 1, 0, 8), Err_WrongTrack);
}

TEST(sector_invalid_sector_number)
{
    SyntheticSector s = makeSector(2, 10);
    uint8_t         out[HeathSectorBytes_c];

    CHECK_EQ(decode(s, out), Err_InvalidSector);
}

TEST(sector_bad_header_checksum)
{
    SyntheticSector s = makeSector(3, 1);
    s.corruptHeaderChecksum = true;

    uint8_t out[HeathSectorBytes_c];
    CHECK_EQ(decode(s, out), Err_InvalidHeaderChecksum);
}

TEST(sector_bad_data_checksum)
{
    SyntheticSector s = makeSector(3, 1);
    s.corruptDataChecksum = true;

    uint8_t out[HeathSectorBytes_c];
    CHECK_EQ(decode(s, out), Err_InvalidDataChecksum);
}

TEST(sector_missing_data_sync)
{
    SyntheticSector s = makeSector(3, 1);
    s.omitDataSync = true;

    uint8_t out[HeathSectorBytes_c];
    CHECK_EQ(decode(s, out), Err_MissingDataSync);
}

TEST(sector_missing_header_sync)
{
    // blank (formatted-but-empty or unformatted) media
    std::vector<uint8_t> raw = fmEncodeBits({}, HeathSectorRawBytes_c);
    uint8_t              out[HeathSectorBytes_c];

    CHECK_EQ(decodeHeathHardSector(raw.data(), out, 1, 0, 0, 0), Err_MissingHeaderSync);
}

TEST(sector_no_signal)
{
    // no flux transitions at all; must fail cleanly, not crash
    std::vector<uint8_t> raw(HeathSectorRawBytes_c, 0);
    uint8_t              out[HeathSectorBytes_c];

    CHECK(decodeHeathHardSector(raw.data(), out, 1, 0, 0, 0) != No_Error);
}


// ---------------------------------------------------------------------------
// decodeHeathHardSectorRobust()
// ---------------------------------------------------------------------------

static int
decodeRobust(const SyntheticSector &s, uint8_t *out, HeathDecodeMethod &how)
{
    std::vector<uint8_t> raw = encodeRawSector(s);

    return decodeHeathHardSectorRobust(raw.data(), out, 1, 0, s.track, s.sector, &how);
}

//! the 256 data bytes after the first sync following the header, as
//! Sector::getSectorDataOffset() finds them
static bool
storedDataMatches(const uint8_t *out, const SyntheticSector &s)
{
    int pos = 0;
    while ((pos < HeathSectorBytes_c) && (out[pos] != PrefixSyncChar_c))
    {
        pos++;
    }
    pos += 5;
    while ((pos < HeathSectorBytes_c) && (out[pos] != PrefixSyncChar_c))
    {
        pos++;
    }
    pos++;
    return (pos + 256 <= HeathSectorBytes_c) && (memcmp(&out[pos], s.data, 256) == 0);
}

TEST(robust_matches_standard_on_good_sectors)
{
    // a sector the standard decode reads comes out byte for byte the same
    for (unsigned offset = 0; offset < 8; offset++)
    {
        for (bool odd : { false, true })
        {
            SyntheticSector s = makeSector(12, 3, offset);
            s.bitOffset = offset;
            s.oddPhase  = odd;

            uint8_t           standard[HeathSectorBytes_c], robust[HeathSectorBytes_c];
            HeathDecodeMethod how;
            CHECK_EQ(decode(s, standard), No_Error);
            CHECK_EQ(decodeRobust(s, robust, how), No_Error);
            CHECK_EQ(how, HeathDecode_Standard);
            CHECK_MSG(memcmp(standard, robust, HeathSectorBytes_c) == 0, "offset " << offset << " odd " << odd);
        }
    }
}

TEST(robust_finds_late_data_block)
{
    // As on CPM_2.2.03-4: the sector was rewritten with its data block
    // starting late, leaving the old data sync in front of junk. The real
    // data follows a later sync with a zero byte ahead of it.
    SyntheticSector s = makeSector(29, 2);
    s.lateDataPrefix  = { PrefixSyncChar_c, 0x55, 0x12, 0x9a, 0x33, 0x47, 0xc1, 0x08, 0x6e, 0x21, 0x00, 0x00 };

    uint8_t           out[HeathSectorBytes_c];
    HeathDecodeMethod how;
    CHECK_EQ(decode(s, out), Err_InvalidDataChecksum);
    CHECK_EQ(decodeRobust(s, out, how), No_Error);
    CHECK_EQ(how, HeathDecode_LaterDataSync);
    CHECK(storedDataMatches(out, s));
}

TEST(robust_later_sync_needs_zero_byte_ahead)
{
    // a later sync without a zero byte ahead of it is not a data sync
    SyntheticSector s = makeSector(29, 2);
    s.lateDataPrefix  = { PrefixSyncChar_c, 0x55, 0x12, 0x9a, 0x33, 0x47, 0xc1, 0x08, 0x6e, 0x21, 0x00, 0x44 };

    uint8_t           out[HeathSectorBytes_c];
    HeathDecodeMethod how;
    CHECK(decodeRobust(s, out, how) != No_Error);
}

TEST(robust_repairs_bit_at_phase_slip)
{
    // As on CPM_2.2.03-4 track 40: with the cells read data-first, a
    // spurious 0 cell just before a 1 data cell turns that bit into 0 and
    // flips the cell phase for the rest of the block. Only that one bit is
    // wrong, and it sits at the slip.
    SyntheticSector s = makeSector(40, 7);
    s.data[100]                 = 0x02;           // bit 1 set, bits 0 and 2 clear
    s.oddPhase                  = true;
    s.extraCellBeforeDataCell   = 100 * 8 + 1;

    uint8_t           out[HeathSectorBytes_c];
    HeathDecodeMethod how;
    CHECK_EQ(decode(s, out), Err_InvalidDataChecksum);
    CHECK_EQ(decodeRobust(s, out, how), No_Error);
    CHECK_EQ(how, HeathDecode_SlipRepair);
    CHECK(storedDataMatches(out, s));
}

TEST(robust_bit_serial_handles_extra_cell)
{
    // a spurious 0 cell before a clock adds a bit to the fixed-pair decode,
    // shifting the rest of the block; the bit-serial decode skips it
    SyntheticSector s = makeSector(5, 8);
    s.extraCellBeforeClockCell = 100 * 8 + 3;

    uint8_t           out[HeathSectorBytes_c];
    HeathDecodeMethod how;
    CHECK_EQ(decode(s, out), Err_InvalidDataChecksum);
    CHECK_EQ(decodeRobust(s, out, how), No_Error);
    CHECK_EQ(how, HeathDecode_BitSerial);
    CHECK(storedDataMatches(out, s));
}

TEST(robust_leaves_header_errors_alone)
{
    // a bad header means this isn't the sector asked for; nothing to repair
    SyntheticSector s = makeSector(7, 0);
    uint8_t         standard[HeathSectorBytes_c], robust[HeathSectorBytes_c];

    std::vector<uint8_t> raw = encodeRawSector(s);
    HeathDecodeMethod    how;
    CHECK_EQ(decodeHeathHardSector(raw.data(), standard, 1, 0, 8, 0), Err_WrongTrack);
    CHECK_EQ(decodeHeathHardSectorRobust(raw.data(), robust, 1, 0, 8, 0, &how), Err_WrongTrack);
    CHECK_EQ(how, HeathDecode_Standard);
    CHECK(memcmp(standard, robust, HeathSectorBytes_c) == 0);
}

TEST(robust_does_not_pass_a_bad_checksum)
{
    // a plain bad data checksum, no slip or late block: still an error
    SyntheticSector s = makeSector(3, 1);
    s.corruptDataChecksum = true;

    uint8_t           out[HeathSectorBytes_c];
    HeathDecodeMethod how;
    CHECK_EQ(decodeRobust(s, out, how), Err_InvalidDataChecksum);
}
