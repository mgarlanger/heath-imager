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

//! how decodeHeathHardSectorRobust() got its result
enum HeathDecodeMethod
{
    HeathDecode_Standard,       //!< decodeHeathHardSector() as is
    HeathDecode_LaterDataSync,  //!< data block found after a later data sync
    HeathDecode_SlipRepair,     //!< one data bit at a clock phase slip set to 1
    HeathDecode_BitSerial,      //!< Decode::decodeFM_new() instead of decodeFM()
};

//!
//! Decode one raw sector, trying harder when the data block is bad.
//!
//! Runs decodeHeathHardSector() first, so any sector it decodes comes out
//! byte for byte the same. Only if the header is good but the data block
//! fails does it go further:
//!
//!  1. Later data syncs. A sector rewritten with its data block starting
//!     late leaves the old data sync in place; the real data follows a
//!     later sync with a zero byte ahead of it.
//!  2. Slip repair. Where the clock phase slips inside the data block, the
//!     data bit at the slip can read as 0 instead of 1. With at most
//!     MaxSlipsRepaired_c slips, each such bit is tried as 1, one at a time.
//!  3. Bit-serial decode with Decode::decodeFM_new(), which realigns on the
//!     clock and reads some marginal spots that fixed cell pairs get wrong.
//!
//! Every extra candidate is another chance for the 8-bit checksum to pass
//! by accident (about 1 in 256), so the search is kept small: at most a few
//! data syncs, at most 2 * MaxSlipsRepaired_c bit edits for each, and one
//! bit-serial decode.
//!
//! @param raw       raw buffer, HeathSectorRawBytes_c bytes
//! @param out       output buffer, HeathSectorBytes_c bytes, always written.
//!                  On a repaired result it holds the header, zero gap, the
//!                  data sync and the data, so the first sync after the
//!                  header is the one that was used.
//! @param numSides  number of sides of the disk (1 or 2)
//! @param side      side the sector was read from
//! @param track     logical track the sector was read from
//! @param sector    sector number that was read
//! @param method    if not null, set to how the result was obtained
//!
//! @return No_Error or one of the Err_* codes from disk_util.h; on failure,
//!         the code and out are those of decodeHeathHardSector()
//!
int decodeHeathHardSectorRobust(const uint8_t     *raw,
                                uint8_t           *out,
                                uint8_t            numSides,
                                uint8_t            side,
                                uint8_t            track,
                                uint8_t            sector,
                                HeathDecodeMethod *method = nullptr);

#endif
