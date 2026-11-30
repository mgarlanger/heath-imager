//! \file test_decode.cpp
//!
//! Unit tests for FM decoding.
//!

#include "test_framework.h"
#include "test_util.h"

#include "decode.h"

#include <random>

using namespace test;

static std::vector<bool>
bytesToBitsMsbFirst(const std::vector<uint8_t> &bytes)
{
    std::vector<bool> bits;
    for (uint8_t b : bytes)
    {
        for (int i = 7; i >= 0; i--)
        {
            bits.push_back((b >> i) & 1);
        }
    }
    return bits;
}

TEST(decode_fm_roundtrip)
{
    std::mt19937         rng(1234);
    std::vector<uint8_t> data(350);
    for (auto &b : data)
    {
        b = rng() & 0xff;
    }

    std::vector<uint8_t> raw = fmEncodeBits(bytesToBitsMsbFirst(data), data.size() * 2);
    std::vector<uint8_t> out(data.size(), 0xaa);

    CHECK_EQ(Decode::decodeFM(out.data(), raw.data(), data.size()), 0);
    CHECK(out == data);
}

TEST(decode_fm_all_byte_values)
{
    std::vector<uint8_t> data;
    for (int i = 0; i < 256; i++)
    {
        data.push_back(i);
    }

    std::vector<uint8_t> raw = fmEncodeBits(bytesToBitsMsbFirst(data), data.size() * 2);
    std::vector<uint8_t> out(data.size());

    Decode::decodeFM(out.data(), raw.data(), data.size());
    for (int i = 0; i < 256; i++)
    {
        CHECK_EQ(out[i], data[i]);
    }
}

TEST(decode_fm_tolerates_odd_phase)
{
    // The FC5025 can start mid bit-cell.  The decoder resynchronises on the
    // clock, emitting one extra leading bit; alignSector() later absorbs the
    // bit offset when it searches for the sync byte.
    std::vector<uint8_t> data(64);
    for (size_t i = 0; i < data.size(); i++)
    {
        data[i] = (i * 37 + 11) & 0xff;
    }

    std::vector<uint8_t> raw = fmEncodeBits(bytesToBitsMsbFirst(data), data.size() * 2, true);
    std::vector<uint8_t> out(data.size());

    Decode::decodeFM(out.data(), raw.data(), data.size());
    CHECK_EQ(out[0], data[0] >> 1);
    for (size_t i = 1; i < data.size(); i++)
    {
        uint8_t expected = (uint8_t) ((data[i] >> 1) | (data[i - 1] << 7));
        CHECK_EQ(out[i], expected);
    }
}

TEST(decode_fm_garbage_does_not_crash)
{
    std::vector<uint8_t> raw(700, 0x00);   // no clock bits at all
    std::vector<uint8_t> out(350);

    CHECK_EQ(Decode::decodeFM(out.data(), raw.data(), out.size()), 0);
}
