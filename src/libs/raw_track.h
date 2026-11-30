//! \file raw_track.h
//!
//! Handles the raw data from fc5025
//!

#ifndef __RAW_TRACK_H__
#define __RAW_TRACK_H__

#include <vector>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <fstream>

class RawSector;

class RawTrack {

public:

    RawTrack(uint8_t   side,
             uint8_t   track);

    RawTrack(uint8_t  *buf,
             uint32_t  size,
             uint32_t &length);

    ~RawTrack();

    bool addRawSector(RawSector    *sector);
    bool writeToFile(std::ofstream &file);

    uint8_t    getSideNumber() const  { return side_m; }
    uint8_t    getTrackNumber() const { return track_m; }
    size_t     getSectorCount() const { return sectors_m.size(); }
    RawSector *getSector(size_t index) const;

    static const unsigned char headerSize_c = 7;

private:

    std::vector<RawSector *> sectors_m;
    uint8_t                  side_m;
    uint8_t                  track_m;
    uint32_t                 size_m;

};

#endif
