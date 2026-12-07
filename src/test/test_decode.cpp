//! \file test_decode.cpp
//!
//! Unit tests for FM decoding.
//!

#include "test_framework.h"
#include "test_util.h"

#include "decode.h"

#include <algorithm>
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


// ---------------------------------------------------------------------------
// decodeFM_new() alongside decodeFM()
//
// The two decoders agree on clean input. They differ on damaged input:
// decodeFM() works on fixed cell pairs, so it never gains or loses a bit for
// a damaged clock (at worst one bit is wrong); decodeFM_new() skips any 0
// where it expects a clock, so it realigns after an extra cell but drops a
// data bit for a missing clock or a dropped cell.
// ---------------------------------------------------------------------------

//! FM cells (clock, data, clock, data, ...) for MSB-first bytes
static std::vector<bool>
fmCells(const std::vector<uint8_t> &bytes)
{
    std::vector<bool> cells;
    for (bool b : bytesToBitsMsbFirst(bytes))
    {
        cells.push_back(true);
        cells.push_back(b);
    }
    return cells;
}

//! pack cells into rawBytes bytes, padding with encoded zeros (clock only)
static std::vector<uint8_t>
packCells(std::vector<bool> cells, size_t rawBytes)
{
    while (cells.size() < rawBytes * 8)
    {
        cells.push_back(true);
        cells.push_back(false);
    }

    std::vector<uint8_t> raw(rawBytes, 0);
    for (size_t i = 0; i < rawBytes * 8; i++)
    {
        if (cells[i])
        {
            raw[i / 8] |= (0x80 >> (i % 8));
        }
    }
    return raw;
}

//! pack MSB-first bits into count bytes, zero padded
static std::vector<uint8_t>
packBits(const std::vector<bool> &bits, size_t count)
{
    std::vector<uint8_t> out(count, 0);
    for (size_t i = 0; (i < bits.size()) && (i < count * 8); i++)
    {
        if (bits[i])
        {
            out[i / 8] |= (0x80 >> (i % 8));
        }
    }
    return out;
}

//! data bits with the first 0 bit at or after index from removed
static std::vector<bool>
dropFirstZeroFrom(std::vector<bool> bits, size_t from)
{
    for (size_t i = from; i < bits.size(); i++)
    {
        if (!bits[i])
        {
            bits.erase(bits.begin() + i);
            break;
        }
    }
    return bits;
}

//! 64 varied bytes ending in zeros, so the padded tail can't affect checks
static std::vector<uint8_t>
compareData()
{
    std::vector<uint8_t> data(64);
    for (size_t i = 0; i < data.size(); i++)
    {
        data[i] = (i < data.size() - 4) ? (uint8_t) ((i * 37 + 11) ^ 0x5a) : 0;
    }
    return data;
}

static std::vector<uint8_t>
runDecodeFM(std::vector<uint8_t> raw, size_t count)
{
    std::vector<uint8_t> out(count, 0xaa);
    Decode::decodeFM(out.data(), raw.data(), count);
    return out;
}

static std::vector<uint8_t>
runDecodeFMNew(std::vector<uint8_t> raw, size_t count)
{
    std::vector<uint8_t> out(count, 0xaa);
    Decode::decodeFM_new(out.data(), raw.data(), count);
    return out;
}

//! compare the first count bytes (the tail holds padding)
static bool
sameHead(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, size_t count)
{
    return std::equal(a.begin(), a.begin() + count, b.begin());
}

TEST(decode_fm_new_matches_decode_fm_on_clean_input)
{
    // regression: decodeFM_new never went back to waiting for a clock, so
    // every clock after the first was decoded as data
    std::mt19937         rng(99);
    std::vector<uint8_t> data(350);
    for (auto &b : data)
    {
        b = rng() & 0xff;
    }
    for (int i = 0; i < 256; i++)
    {
        data[i] = i;
    }

    std::vector<uint8_t> raw = fmEncodeBits(bytesToBitsMsbFirst(data), data.size() * 2);

    CHECK(runDecodeFMNew(raw, data.size()) == data);
    CHECK(runDecodeFM(raw, data.size()) == data);
}

TEST(decode_fm_new_realigns_after_odd_phase)
{
    // read starts on a data cell: one extra 0 cell ahead of the first clock
    std::vector<uint8_t> data  = compareData();
    std::vector<bool>    cells = fmCells(data);
    cells.insert(cells.begin(), false);
    std::vector<uint8_t> raw = packCells(cells, data.size() * 2);

    // decodeFM_new skips the 0 as a missing clock and decodes the data as is
    CHECK(sameHead(runDecodeFMNew(raw, data.size()), data, data.size() - 1));

    // decodeFM keeps cell pairs, so its output is one bit late (alignSector
    // absorbs that later)
    std::vector<bool> late = bytesToBitsMsbFirst(data);
    late.insert(late.begin(), false);
    CHECK(sameHead(runDecodeFM(raw, data.size()), packBits(late, data.size()), data.size() - 1));
}

TEST(decode_fm_new_realigns_after_extra_cell)
{
    // a spurious cell mid-stream, just before bit 200's clock
    const size_t bit = 200;

    for (bool extra : { false, true })
    {
        std::vector<uint8_t> data  = compareData();
        std::vector<bool>    cells = fmCells(data);
        cells.insert(cells.begin() + bit * 2, extra);
        std::vector<uint8_t> raw = packCells(cells, data.size() * 2);

        std::vector<bool> bits = bytesToBitsMsbFirst(data);

        // decodeFM pairs the extra cell with bit 200's clock and emits one
        // extra bit for it: 1 if the extra cell is 1, 0 otherwise
        std::vector<bool> oldBits = bits;
        oldBits.insert(oldBits.begin() + bit, extra);
        CHECK_MSG(sameHead(runDecodeFM(raw, data.size()), packBits(oldBits, data.size()), data.size() - 2),
                  "decodeFM, extra cell " << extra);

        // decodeFM_new skips an extra 0 and loses nothing; an extra 1 is taken
        // as a clock, and the misalignment lasts until a 0 data bit lands
        // where a clock is expected
        std::vector<uint8_t> out = runDecodeFMNew(raw, data.size());
        if (!extra)
        {
            CHECK_MSG(sameHead(out, data, data.size() - 2), "decodeFM_new, extra 0 cell");
        }
        else
        {
            // bytes before the extra cell are always right
            CHECK_MSG(sameHead(out, data, bit / 8), "decodeFM_new, extra 1 cell");
        }
    }
}

TEST(decode_fm_new_loses_a_bit_for_missing_clock)
{
    // bit 200's clock cell reads as 0 (weak flux), with no change in timing
    const size_t bit = 200;

    for (bool dataBit : { false, true })
    {
        std::vector<uint8_t> data = compareData();

        // pick data so bit 200 is the value under test
        data[bit / 8] = dataBit ? (data[bit / 8] | (0x80 >> (bit % 8)))
                                : (data[bit / 8] & ~(0x80 >> (bit % 8)));
        std::vector<bool> bits = bytesToBitsMsbFirst(data);

        std::vector<bool> cells = fmCells(data);
        cells[bit * 2] = false;
        std::vector<uint8_t> raw = packCells(cells, data.size() * 2);

        // decodeFM keeps alignment; the damaged pair reads as 0, so only a 1
        // data bit there comes out wrong
        std::vector<bool> oldBits = bits;
        oldBits[bit] = false;
        CHECK_MSG(runDecodeFM(raw, data.size()) == packBits(oldBits, data.size()),
                  "decodeFM, data bit " << dataBit);

        // decodeFM_new loses one data bit: the first 0 bit at or after bit
        // 200. Everything after it comes out one bit early.
        CHECK_MSG(sameHead(runDecodeFMNew(raw, data.size()),
                           packBits(dropFirstZeroFrom(bits, bit), data.size()), data.size() - 2),
                  "decodeFM_new, data bit " << dataBit);
    }
}

TEST(decode_fm_new_loses_a_bit_for_dropped_cell)
{
    // bit 200's clock cell is missing entirely (a timing slip)
    const size_t bit = 200;

    std::vector<uint8_t> data  = compareData();
    std::vector<bool>    bits  = bytesToBitsMsbFirst(data);
    std::vector<bool>    cells = fmCells(data);
    cells.erase(cells.begin() + bit * 2);
    std::vector<uint8_t> raw = packCells(cells, data.size() * 2);

    // decodeFM: from here on every pair is (data, clock), and since a clock
    // is always 1 that still decodes to the data bit, so nothing is lost
    CHECK(sameHead(runDecodeFM(raw, data.size()), data, data.size() - 2));

    // decodeFM_new loses the first 0 bit at or after bit 200
    CHECK(sameHead(runDecodeFMNew(raw, data.size()),
                   packBits(dropFirstZeroFrom(bits, bit), data.size()), data.size() - 2));
}
