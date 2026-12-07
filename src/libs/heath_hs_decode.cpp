//! \file heath_hs_decode.cpp
//!
//! Hardware-independent decoding of a raw Heath hard-sectored sector.
//!

#include "heath_hs_decode.h"
#include "decode.h"
#include "disk_util.h"

#include <string.h>

#include <algorithm>
#include <vector>


//! Decode one raw sector as read from the FC5025.
//!
//! @param raw       raw buffer, HeathSectorRawBytes_c bytes
//! @param out       output buffer, HeathSectorBytes_c bytes, always written
//! @param numSides  number of sides of the disk (1 or 2)
//! @param side      side the sector was read from
//! @param track     logical track the sector was read from
//! @param sector    sector number that was read
//!
//! @return status
//!
int
decodeHeathHardSector(const uint8_t *raw,
                      uint8_t       *out,
                      uint8_t        numSides,
                      uint8_t        side,
                      uint8_t        track,
                      uint8_t        sector)
{
    uint8_t rawCopy[HeathSectorRawBytes_c];   // decodeFM does not take a const buffer
    uint8_t data[HeathSectorBytes_c];         // after removing clock-bits

    memcpy(rawCopy, raw, sizeof(rawCopy));
    memset(out, 0, HeathSectorBytes_c);

    if (Decode::decodeFM(data, rawCopy, HeathSectorBytes_c) != 0)
    {
        return Err_InvalidClocksBits;
    }

    // double-sided disks store the side in bit 0 of the header track number
    uint8_t expectedTrackNum = (numSides == 2) ? ((track << 1) + side) : track;

    return processSector(data, out, HeathSectorBytes_c, side, expectedTrackNum, sector);
}


//! Serial bit stream of a raw sector, as decodeFM() sees it: one bit per
//! cell pair, 1 only for a "11" pair. Since a clock is always 1, this reads
//! data correctly in either cell phase.
//!
class SerialBits
{
public:
    explicit SerialBits(const uint8_t *raw): raw_m(raw) {}

    //! number of serial bits
    static int size() { return HeathSectorRawBytes_c * 4; }

    //! raw FM cell i (0 past the end)
    int cell(int i) const
    {
        return (i >= 0 && i < HeathSectorRawBytes_c * 8) ? (raw_m[i / 8] >> (7 - (i % 8))) & 1 : 0;
    }

    //! serial bit i
    int bit(int i) const { return cell(2 * i) & cell(2 * i + 1); }

    //! byte whose least significant bit is serial bit i (H17 data is sent LSB first)
    uint8_t byteAt(int i) const
    {
        uint8_t val = 0;
        for (int b = 0; b < 8; b++)
        {
            val |= bit(i + b) << b;
        }
        return val;
    }

    //! a sync byte at serial bit i with a full zero byte ahead of it
    bool syncAt(int i) const
    {
        if ((i < 8) || (byteAt(i) != PrefixSyncChar_c))
        {
            return false;
        }
        return byteAt(i - 8) == 0;
    }

private:
    const uint8_t *raw_m;
};


//! checksum of 256 data bytes matches the byte after them
static bool
dataChecksumOk(const uint8_t *data)
{
    uint8_t checkSum = 0;

    for (int i = 0; i < 256; i++)
    {
        checkSum = updateChecksum(checkSum, data[i]);
    }
    return checkSum == data[256];
}


//! Serial bits in a data block that sit at a clock phase slip: where a "10"
//! zero pair (clock first) changes to "01" (data first) or back, the zero
//! bits on either side of the change.
static std::vector<int>
slipBits(const SerialBits &bits, int dataStart)
{
    std::vector<int> result;
    int              lastPhase = -1;
    int              lastBit   = -1;

    for (int b = 0; b < 257 * 8; b++)
    {
        int first  = bits.cell(2 * (dataStart + b));
        int second = bits.cell(2 * (dataStart + b) + 1);

        if (first == second)
        {
            continue;
        }

        int phase = first ? 0 : 1;
        if ((lastPhase >= 0) && (phase != lastPhase))
        {
            result.push_back(lastBit);
            result.push_back(b);
        }
        lastPhase = phase;
        lastBit   = b;
    }
    return result;
}


//! Search the data syncs after a good header for a data block that passes
//! its checksum, as is or with one bit repaired at a clock phase slip.
//!
//! @return true and out filled (header, zero gap, data block) on success
static bool
searchDataSyncs(const SerialBits  &bits,
                uint8_t            expectedTrackNum,
                uint8_t            sector,
                uint8_t           *out,
                HeathDecodeMethod &how)
{
    const int MaxDataSyncs_c     = 4;
    const int MaxSlipsRepaired_c = 2;
    const int HeaderBits_c       = 5 * 8;
    const int DataBlockBits_c    = 258 * 8;     // sync, 256 data, checksum
    const int DataSearchBits_c   = 64 * 8;      // same window as processSector()

    // header: the first sync with a zero byte ahead of it, which must match
    int head = -1;
    for (int i = 8; i + HeaderBits_c <= SerialBits::size(); i++)
    {
        if (bits.syncAt(i))
        {
            head = i;
            break;
        }
    }
    if (head < 0)
    {
        return false;
    }

    uint8_t header[5];
    for (int i = 0; i < 5; i++)
    {
        header[i] = bits.byteAt(head + 8 * i);
    }

    uint8_t headerCheckSum = updateChecksum(updateChecksum(updateChecksum(0, header[1]), header[2]), header[3]);

    if ((header[2] != expectedTrackNum) || (header[3] != sector) || (header[4] != headerCheckSum))
    {
        return false;
    }

    // keep the output byte aligned with the input, as alignSector() does
    const int headByte = std::max(head / 8, 5);

    int syncsTried = 0;
    for (int i = head + HeaderBits_c;
         (i < head + HeaderBits_c + DataSearchBits_c) && (i + DataBlockBits_c <= SerialBits::size()) &&
         (syncsTried < MaxDataSyncs_c);
         i++)
    {
        if (!bits.syncAt(i))
        {
            continue;
        }
        syncsTried++;

        const int dataByte = headByte + (i - head + 4) / 8;
        if (dataByte + 258 > HeathSectorBytes_c)
        {
            break;
        }

        uint8_t data[257];
        for (int b = 0; b < 257; b++)
        {
            data[b] = bits.byteAt(i + 8 + 8 * b);
        }

        bool good = dataChecksumOk(data);
        how       = HeathDecode_LaterDataSync;

        if (!good)
        {
            std::vector<int> slips = slipBits(bits, i + 8);
            if (slips.size() <= 2 * MaxSlipsRepaired_c)
            {
                for (int s : slips)
                {
                    uint8_t mask = 1 << (s % 8);
                    if (data[s / 8] & mask)
                    {
                        continue;
                    }
                    data[s / 8] |= mask;
                    if (dataChecksumOk(data))
                    {
                        good = true;
                        how  = HeathDecode_SlipRepair;
                        break;
                    }
                    data[s / 8] &= ~mask;
                }
            }
        }

        if (good)
        {
            // header, zero gap, then the data block, so the first sync after
            // the header is the one used
            memset(out, 0, HeathSectorBytes_c);
            memcpy(&out[headByte], header, sizeof(header));
            out[dataByte] = PrefixSyncChar_c;
            memcpy(&out[dataByte + 1], data, sizeof(data));
            return true;
        }

        i += 7;
    }

    return false;
}


int
decodeHeathHardSectorRobust(const uint8_t     *raw,
                            uint8_t           *out,
                            uint8_t            numSides,
                            uint8_t            side,
                            uint8_t            track,
                            uint8_t            sector,
                            HeathDecodeMethod *method)
{
    if (method)
    {
        *method = HeathDecode_Standard;
    }

    int status = decodeHeathHardSector(raw, out, numSides, side, track, sector);

    // only a bad data block is worth more work; a bad header means this
    // isn't the sector we wanted
    if ((status != Err_InvalidDataChecksum) && (status != Err_MissingDataSync))
    {
        return status;
    }

    const uint8_t     expectedTrackNum = (numSides == 2) ? ((track << 1) + side) : track;
    HeathDecodeMethod how              = HeathDecode_Standard;
    uint8_t           candidate[HeathSectorBytes_c];

    if (searchDataSyncs(SerialBits(raw), expectedTrackNum, sector, candidate, how))
    {
        memcpy(out, candidate, HeathSectorBytes_c);
        if (method)
        {
            *method = how;
        }
        return No_Error;
    }

    // last resort: bit-serial decode, which realigns on the clock after an
    // extra cell and so reads some marginal spots that fixed pairs do not
    uint8_t rawCopy[HeathSectorRawBytes_c];   // decodeFM_new does not take a const buffer
    uint8_t data[HeathSectorBytes_c];

    memcpy(rawCopy, raw, sizeof(rawCopy));
    memset(data, 0, sizeof(data));
    Decode::decodeFM_new(data, rawCopy, HeathSectorBytes_c);

    if (processSector(data, candidate, HeathSectorBytes_c, side, expectedTrackNum, sector) == No_Error)
    {
        memcpy(out, candidate, HeathSectorBytes_c);
        if (method)
        {
            *method = HeathDecode_BitSerial;
        }
        return No_Error;
    }

    return status;
}
