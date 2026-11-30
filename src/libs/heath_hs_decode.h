//! \file heath_hs_decode.h
//!
//! Hardware-independent decoding of a raw Heath hard-sectored sector.
//!
//! Separated from HeathHSDisk so the decode pipeline can be exercised
//! (for example, by replaying raw reads stored in an h17disk image)
//! without the FC5025 or libusb.
//!

#ifndef __HEATH_HS_DECODE_H__
#define __HEATH_HS_DECODE_H__

#include <stdint.h>

//! bytes in a decoded (clock bits removed) sector buffer
const uint16_t HeathSectorBytes_c    = 350;

//! bytes in a raw sector buffer as read from the FC5025 (data + clock bits)
const uint16_t HeathSectorRawBytes_c = 700;

//!
//! Decode one raw sector as read from the FC5025.
//!
//! Removes the FM clock bits, aligns the header and data blocks to the
//! sync bytes, and validates the header and data checksums.
//!
//! @param raw       raw buffer, HeathSectorRawBytes_c bytes
//! @param out       output buffer, HeathSectorBytes_c bytes, always written
//! @param numSides  number of sides of the disk (1 or 2)
//! @param side      side the sector was read from
//! @param track     logical track the sector was read from
//! @param sector    sector number that was read
//!
//! @return No_Error or one of the Err_* codes from disk_util.h
//!
int decodeHeathHardSector(const uint8_t *raw,
                          uint8_t       *out,
                          uint8_t        numSides,
                          uint8_t        side,
                          uint8_t        track,
                          uint8_t        sector);

#endif
