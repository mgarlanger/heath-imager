//! \file track.h
//!
//! Handles the track data
//!

#ifndef __TRACK_H__
#define __TRACK_H__

#include <vector>
#include <iostream>
#include <fstream>
#include <cstdint>


class Sector;

class Track {

public:

    Track(uint8_t  *buf,
          uint32_t  size,
          uint32_t &length);

    Track(uint8_t  side,
          uint8_t  track);

    ~Track();

    bool addSector(Sector          *sector);
    bool writeToFile(std::ofstream &file);
    bool analyze(bool               validTracks[2][80]);
    bool writeH8D(std::ofstream    &file);
    bool writeRaw(std::ofstream    &file);

    static const uint8_t headerSize_c = 5;
   
    uint8_t getSideNumber();
    uint8_t getTrackNumber();

    Sector *getSector(uint16_t sectorNum);

    //! sectors in the order stored in the image (physical sector slot order)
    size_t  getSectorCount() const          { return sectors_m.size(); }
    Sector *getSectorAt(size_t index) const { return (index < sectors_m.size()) ? sectors_m[index] : nullptr; }

    //! sector stored under this physical sector number, whatever its contents
    Sector *getStoredSector(uint8_t sectorNum) const;

    //! bytes this track takes in the file, header included
    uint32_t getBlockSize() const;

    uint8_t getErrorCount();

    bool dump(int level);
 
private:

    std::vector<Sector *> sectors_m;
    uint8_t               side_m;
    uint8_t               track_m;
    uint16_t              size_m;

};

#endif
