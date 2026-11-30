//! \file test_disk_util.cpp
//!
//! Unit tests for the low-level helpers in disk_util.
//!

#include "test_framework.h"

#include "disk_util.h"

TEST(checksum_matches_reference)
{
    // Heath checksum: XOR, then rotate left one bit
    for (unsigned c = 0; c < 256; c++)
    {
        for (unsigned v = 0; v < 256; v += 7)
        {
            uint8_t x        = c ^ v;
            uint8_t expected = (uint8_t) ((x << 1) | (x >> 7));
            CHECK_EQ(updateChecksum(c, v), expected);
        }
    }
}

TEST(checksum_of_itself_cancels)
{
    // adding the running checksum to itself yields zero, which is how a
    // checksum byte read from disk can be validated
    uint8_t cs = 0;
    for (uint8_t v : { 0x00, 0x05, 0xfd, 0x37, 0x80 })
    {
        cs = updateChecksum(cs, v);
    }
    CHECK_EQ(updateChecksum(cs, cs), 0);
}

TEST(reverse_char)
{
    CHECK_EQ(reverseChar(0x01), 0x80);
    CHECK_EQ(reverseChar(0x80), 0x01);
    CHECK_EQ(reverseChar(0xfd), 0xbf);
    CHECK_EQ(reverseChar(0x0f), 0xf0);

    for (unsigned v = 0; v < 256; v++)
    {
        CHECK_EQ(reverseChar(reverseChar(v)), v);
    }
}

TEST(shift_byte)
{
    // shift 0 takes the first byte, shift 8 the second, both bit reversed
    CHECK_EQ(shiftByte(0x12, 0x34, 0), reverseChar(0x12));
    CHECK_EQ(shiftByte(0x12, 0x34, 8), reverseChar(0x34));

    // shift 4 takes the low nibble of first and high nibble of second
    CHECK_EQ(shiftByte(0x12, 0x34, 4), reverseChar(0x23));
}

TEST(error_strings_cover_all_codes)
{
    for (int e = No_Error; e <= Err_InvalidDataChecksum; e++)
    {
        CHECK(sectorErrorStrings[e] != nullptr);
    }
}
