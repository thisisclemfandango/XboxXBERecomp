#pragma once
#include <bit>
#include <cmath>
#include <cstdint>

// DS3DVOICEDATA levels the title's own 3D pass writes, as Place uses them.
// Dwords: [1] distance, [2] cone, [3,4] written together, [5] front, [6] centre,
// [7] direct, [8] room, [9] pitch, [10,11] azimuth and elevation in degrees.
namespace dsound_place {

struct Levels {
    bool on = false;
    float att = 1;
    float front = 1;
    float back = 0;
    float centre = 1;
    float room = 1;
    float azimuth = 0;
    float elevation = 0;
};

inline float Db(int32_t hundredths) {
    return hundredths <= -10000 ? 0.0f : std::pow(10.0f, hundredths / 2000.0f);
}

// Current mixer path: front and centre from [5,6], back left at 0.
inline Levels FromVoiceData(const uint32_t data[14], bool surround) {
    (void)surround;
    Levels at;
    at.on = true;
    at.att = Db(int32_t(data[1])) * Db(int32_t(data[2]));
    at.front = Db(int32_t(data[5]));
    at.centre = Db(int32_t(data[6]));
    at.azimuth = std::bit_cast<float>(data[10]);
    at.elevation = std::bit_cast<float>(data[11]);
    at.room = Db(int32_t(data[8]));
    return at;
}

}  // namespace dsound_place
