#pragma once
#include <cstdint>
#include <vector>

// NV2A Kelvin pushbuffer methods the D3D8 HLE executes from a title's command stream
namespace d3d {

constexpr uint32_t kPushBeginEnd = 0x17FC;
constexpr uint32_t kPushArrayOffset = 0x1720;
constexpr uint32_t kPushArrayFormat = 0x1760;
constexpr uint32_t kPushArrayEnd = 0x17A0;
constexpr uint32_t kPushElement16 = 0x1800;
constexpr uint32_t kPushElement32 = 0x1808;
constexpr uint32_t kPushDrawArrays = 0x1810;
constexpr uint32_t kPushInlineArray = 0x1818;
constexpr uint32_t kPushNonInc = 0x40000000;
constexpr uint32_t kMaxPushWalk = 16u << 20;

enum class PushDrawKind : uint8_t { Inline, Indexed, Arrays };

struct PushDraw {
    PushDrawKind kind = PushDrawKind::Inline;
    uint32_t prim = 0;
    uint32_t start = 0;
    uint32_t count = 0;
    std::vector<uint32_t> words;
    std::vector<uint32_t> indices;
};

struct PushSink {
    virtual ~PushSink() = default;
    virtual uint32_t Read(uint32_t va) const = 0;
    virtual void OnMethod(uint32_t method, uint32_t value) = 0;
    virtual void OnDraw(const PushDraw& draw) = 0;
};

// Assembles one primitive across Walk slices: BEGIN, vertex feed, END
struct PushExec {
    uint32_t prim = 0;
    std::vector<uint32_t> inline_words;
    std::vector<uint32_t> indices;
    struct Range {
        uint32_t start = 0;
        uint32_t count = 0;
    };
    std::vector<Range> arrays;
    uint32_t array_format[16]{};
    uint32_t array_offset[16]{};
    uint16_t array_dirty = 0;

    void Reset();
    void ClearArrayDirty() { array_dirty = 0; }
    void Finish(PushSink& sink);
    uint32_t Run(PushSink& sink, uint32_t begin, uint32_t end);
};

inline bool IsWalkableSimpleMethod(uint32_t m) {
    return (m >= 0x300 && m <= 0x38C) || m == 0x1D78;
}

inline uint32_t PushHeader(uint32_t method, uint32_t count, bool non_inc = false) {
    return (count << 18) | (method & 0x1FFC) | (non_inc ? kPushNonInc : 0);
}

inline bool InPushBuffer(uint32_t p, uint32_t base, uint32_t size) {
    return base && p >= base && p <= base + size;
}

// True when Walk may read [walk, end) from the scratch buffer or from another device pushbuffer
bool CanDrainPush(uint32_t walk, uint32_t end, uint32_t scratch, uint32_t scratch_size);

}  // namespace d3d
