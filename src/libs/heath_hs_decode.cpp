//! \file heath_hs_decode.cpp
//!
//! Hardware-independent decoding of a raw Heath hard-sectored sector.
//!

#include "heath_hs_decode.h"
#include "decode.h"
#include "disk_util.h"

#include <string.h>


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
