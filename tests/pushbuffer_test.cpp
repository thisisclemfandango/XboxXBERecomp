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

void TestFinishFlushesOpenPrimitiveWithoutEndMethod() {
    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x240000;
    std::vector<uint32_t> words = {
        PushHeader(kPushBeginEnd, 1), 8,
        PushHeader(kPushInlineArray, 4, true), 1, 2, 3, 4,
    };
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(sink.draws.empty(), "open QUADLIST without END waits until Finish");
    exec.Finish(sink);
    Expect(sink.draws.size() == 1 && sink.draws[0].kind == PushDrawKind::Inline && sink.draws[0].prim == 8 &&
               sink.draws[0].words.size() == 4,
           "Finish emits the open QUADLIST primitive and resets PushExec");
    exec.Finish(sink);
    Expect(sink.draws.size() == 1, "second Finish after reset is a no-op");
}

void TestStateChangeFlushesPendingDrawBeforeMutatingState() {
    struct StatefulSink : MemSink {
        uint32_t bound_tex = 0;
        uint32_t blend_on = 0;
        std::vector<std::pair<uint32_t, uint32_t>> draw_states;
        void OnMethod(uint32_t m, uint32_t v) override {
            MemSink::OnMethod(m, v);
            if (IsWalkableSimpleMethod(m) && m == 0x304) blend_on = v;
        }
        void OnDraw(const PushDraw& draw) override {
            MemSink::OnDraw(draw);
            draw_states.push_back({bound_tex, blend_on});
        }
    };

    StatefulSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x250000;
    uint32_t walk = kDev;
    uint32_t put = kDev;

    auto flush = [&]() {
        if (put == walk) return;
        uint32_t begin = walk;
        walk = put;
        if (CanDrainPush(begin, put, 0x100000, 0x10000)) exec.Run(sink, begin, put);
    };
    auto set_tex = [&](uint32_t tex) {
        flush();
        sink.bound_tex = tex;
    };
    auto push_words = [&](const std::vector<uint32_t>& words) {
        sink.WriteStream(put, words);
        put += uint32_t(words.size()) * 4;
    };

    set_tex(0x83755000);
    push_words({
        PushHeader(0x304, 1), 1,
        PushHeader(kPushBeginEnd, 1), 8,
        PushHeader(kPushInlineArray, 4, true), 10, 20, 30, 40,
        PushHeader(kPushBeginEnd, 1), 0,
    });
    // End-of-pass cleanup unbinds the texture; flushing first preserves the bound texture and simple blend state.
    set_tex(0);
    flush();

    Expect(sink.draw_states.size() == 1, "state change flushes queued QUADLIST draw once");
    Expect(sink.draw_states.size() == 1 && sink.draw_states[0].first == 0x83755000 && sink.draw_states[0].second == 1,
           "queued QUADLIST draw sees pre-cleanup texture and walked simple blend state");
}

void TestWalkableSimpleMethodsAndArrayDirty() {
    Expect(IsWalkableSimpleMethod(0x300), "alpha test enable is walkable simple state");
    Expect(IsWalkableSimpleMethod(0x304), "blend enable is walkable simple state");
    Expect(IsWalkableSimpleMethod(0x35C), "zwrite enable is walkable simple state");
    Expect(IsWalkableSimpleMethod(0x1D78), "depth clip control is walkable simple state");
    Expect(!IsWalkableSimpleMethod(0x260), "pixel combiner alpha inputs are not blindly walked");
    Expect(!IsWalkableSimpleMethod(0xA60), "pixel combiner constants are not blindly walked");
    Expect(!IsWalkableSimpleMethod(0x1E60), "pixel combiner count is not blindly walked");

    MemSink sink;
    PushExec exec;
    constexpr uint32_t kDev = 0x260000;
    std::vector<uint32_t> words = {
        PushHeader(kPushArrayOffset + 4 * 3, 1), 0x02000000,
        PushHeader(kPushArrayFormat + 4 * 3, 1), 0x00001832,
    };
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(exec.array_dirty == (1u << 3), "array offset/format sets matching array_dirty bit");
    exec.ClearArrayDirty();
    Expect(exec.array_dirty == 0, "ClearArrayDirty clears array_dirty mask");
}

}  // namespace

int main() {
    TestInlineArrayDraw();
    TestArrayElementAndDrawArrays();
    TestIdempotentDrain();
    TestWalkContinuesAfterPartialPut();
    TestFinishFlushesOpenPrimitiveWithoutEndMethod();
    TestStateChangeFlushesPendingDrawBeforeMutatingState();
    TestWalkableSimpleMethodsAndArrayDirty();
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
