#pragma once
#include <bit>
#include <cmath>
#include <cstdint>

// DS3DVOICEDATA levels the title's own 3D pass writes, as Place uses them.
// Dwords: [1] distance, [2] cone, [3] front/centre share, [4] back, [5] front,
// [6] centre, [7] direct, [8] room, [9] pitch, [10,11] azimuth and elevation.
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

// Distance and cone stay in att. Front and centre share [3] and [7]; back is [4]
// and [7], and stays silent on a stereo output.
inline Levels FromVoiceData(const uint32_t data[14], bool surround) {
    Levels at;
    at.on = true;
    at.att = Db(int32_t(data[1])) * Db(int32_t(data[2]));
    float direct = Db(int32_t(data[7]));
    float share = Db(int32_t(data[3]));
    at.front = direct * share * Db(int32_t(data[5]));
    at.centre = direct * share * Db(int32_t(data[6]));
    at.back = surround ? direct * Db(int32_t(data[4])) : 0.0f;
    at.azimuth = std::bit_cast<float>(data[10]);
    at.elevation = std::bit_cast<float>(data[11]);
    at.room = Db(int32_t(data[8]));
    return at;
}

}  // namespace dsound_place
