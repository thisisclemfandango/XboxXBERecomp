// Regression tests for guest-written NV2A device pushbuffer draws.
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

#include "xdk/push_exec.h"

using namespace d3d;

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

struct MemSink : PushSink {
    std::map<uint32_t, uint32_t> mem;
    std::vector<PushDraw> draws;
    std::vector<std::pair<uint32_t, uint32_t>> methods;

    uint32_t Read(uint32_t va) const override {
        auto it = mem.find(va);
        return it == mem.end() ? 0 : it->second;
    }
    void OnMethod(uint32_t method, uint32_t value) override { methods.push_back({method, value}); }
    void OnDraw(const PushDraw& draw) override { draws.push_back(draw); }

    void WriteStream(uint32_t at, const std::vector<uint32_t>& words) {
        for (uint32_t i = 0; i < words.size(); i++) mem[at + i * 4] = words[i];
    }
};

// Device pushbuffer holding BEGIN, non-incrementing INLINE_ARRAY, END, as MA2 writes it
std::vector<uint32_t> InlineTriangleStream() {
    return {
        PushHeader(kPushBeginEnd, 1), 5,
        PushHeader(kPushInlineArray, 4, true), 0x11111111, 0x22222222, 0x33333333, 0x44444444,
        PushHeader(kPushBeginEnd, 1), 0,
    };
}

void TestInlineArrayDraw() {
    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x200000;
    auto words = InlineTriangleStream();
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(sink.draws.size() == 1, "inline array END emits one draw");
    if (sink.draws.size() == 1) {
        const PushDraw& d = sink.draws[0];
        Expect(d.kind == PushDrawKind::Inline, "inline array draw kind");
        Expect(d.prim == 5, "inline array primitive is triangles");
        Expect(d.words.size() == 4, "inline array keeps four dwords");
        Expect(d.words.size() == 4 && d.words[0] == 0x11111111 && d.words[3] == 0x44444444,
               "inline array payload matches the pushbuffer");
    }
}

void TestArrayElementAndDrawArrays() {
    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x210000;
    std::vector<uint32_t> words = {
        PushHeader(kPushArrayFormat, 1), 0x00000032,          // float2, stride in the high bits left 0
        PushHeader(kPushArrayOffset, 1), 0x00100000,
        PushHeader(kPushBeginEnd, 1), 5,
        PushHeader(kPushElement16, 1), 0x00020001,            // indices 1 then 2
        PushHeader(kPushElement32, 1), 3,
        PushHeader(kPushDrawArrays, 1), (2u << 24) | 4u,      // start 4, count 3
        PushHeader(kPushBeginEnd, 1), 0,
    };
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(exec.array_format[0] == 0x00000032, "array format method is stored");
    Expect(exec.array_offset[0] == 0x00100000, "array offset method is stored");
    bool indexed = false, arrays = false;
    for (const PushDraw& d : sink.draws) {
        if (d.kind == PushDrawKind::Indexed) {
            indexed = d.prim == 5 && d.indices.size() == 3 && d.indices[0] == 1 && d.indices[1] == 2 && d.indices[2] == 3;
        }
        if (d.kind == PushDrawKind::Arrays) {
            arrays = d.prim == 5 && d.start == 4 && d.count == 3;
        }
    }
    Expect(indexed, "ARRAY_ELEMENT16 and ARRAY_ELEMENT32 emit one indexed draw");
    Expect(arrays, "DRAW_ARRAYS emits a bound-stream range draw");
}

void TestIdempotentDrain() {
    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x220000;
    auto words = InlineTriangleStream();
    sink.WriteStream(kDev, words);
    uint32_t end = kDev + uint32_t(words.size()) * 4;
    uint32_t walk = kDev;
    Expect(CanDrainPush(walk, end, 0x100000, 0x10000), "device pushbuffer outside scratch can drain");
    if (CanDrainPush(walk, end, 0x100000, 0x10000)) exec.Run(sink, walk, end);
    walk = end;
    Expect(sink.draws.size() == 1, "first drain executes the inline draw");
    if (CanDrainPush(walk, end, 0x100000, 0x10000)) exec.Run(sink, walk, end);
    Expect(sink.draws.size() == 1, "second drain of the same put does not execute again");

    // MakeRequestedSpace rewinds put to the scratch start after the drain cursor has caught up
    constexpr uint32_t kScratch = 0x100000;
    walk = kScratch;
    uint32_t put = kScratch;
    if (CanDrainPush(walk, put, kScratch, 0x10000)) exec.Run(sink, walk, put);
    Expect(sink.draws.size() == 1, "drain across MakeRequestedSpace rewind stays idle");
}

void TestWalkContinuesAfterPartialPut() {
    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x230000;
    std::vector<uint32_t> first = {PushHeader(kPushBeginEnd, 1), 5, PushHeader(kPushInlineArray, 2, true), 7, 8};
    std::vector<uint32_t> rest = {PushHeader(kPushInlineArray, 2, true), 9, 10, PushHeader(kPushBeginEnd, 1), 0};
    sink.WriteStream(kDev, first);
    uint32_t mid = kDev + uint32_t(first.size()) * 4;
    exec.Run(sink, kDev, mid);
    Expect(sink.draws.empty(), "open BEGIN without END does not draw yet");
    sink.WriteStream(mid, rest);
    uint32_t end = mid + uint32_t(rest.size()) * 4;
    exec.Run(sink, mid, end);
    Expect(sink.draws.size() == 1 && sink.draws[0].words.size() == 4, "later drain finishes the open inline primitive");
}

}  // namespace

int main() {
    TestInlineArrayDraw();
    TestArrayElementAndDrawArrays();
    TestIdempotentDrain();
    TestWalkContinuesAfterPartialPut();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
