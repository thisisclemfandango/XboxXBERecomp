#include "xdk/push_exec.h"

namespace d3d {

void PushExec::Reset() {
    prim = 0;
    inline_words.clear();
    indices.clear();
    arrays.clear();
}

static void EmitDraws(PushExec& exec, PushSink& sink) {
    if (!exec.prim) return;
    if (!exec.inline_words.empty()) {
        PushDraw draw;
        draw.kind = PushDrawKind::Inline;
        draw.prim = exec.prim;
        draw.count = uint32_t(exec.inline_words.size());
        draw.words = exec.inline_words;
        sink.OnDraw(draw);
    }
    if (!exec.indices.empty()) {
        PushDraw draw;
        draw.kind = PushDrawKind::Indexed;
        draw.prim = exec.prim;
        draw.count = uint32_t(exec.indices.size());
        draw.indices = exec.indices;
        sink.OnDraw(draw);
    }
    for (const PushExec::Range& range : exec.arrays) {
        PushDraw draw;
        draw.kind = PushDrawKind::Arrays;
        draw.prim = exec.prim;
        draw.start = range.start;
        draw.count = range.count;
        sink.OnDraw(draw);
    }
}

void PushExec::Finish(PushSink& sink) {
    EmitDraws(*this, sink);
    Reset();
}

uint32_t PushExec::Run(PushSink& sink, uint32_t begin, uint32_t end) {
    uint32_t p = begin;
    for (; begin && p + 4 <= end;) {
        uint32_t head = sink.Read(p), method = head & 0x1FFC, n = (head >> 18) & 0x7FF;
        p += 4;
        if ((head & 0xA0030003) || n * 4 > end - p) break;
        for (uint32_t i = 0; i < n; i++, p += 4) {
            uint32_t m = head & kPushNonInc ? method : method + i * 4;
            uint32_t v = sink.Read(p);
            if (m >= kPushArrayOffset && m < kPushArrayFormat) {
                uint32_t slot = (m - kPushArrayOffset) / 4;
                if (slot < 16) {
                    array_offset[slot] = v;
                    array_dirty |= uint16_t(1u << slot);
                }
            } else if (m >= kPushArrayFormat && m < kPushArrayEnd) {
                uint32_t slot = (m - kPushArrayFormat) / 4;
                if (slot < 16) {
                    array_format[slot] = v;
                    array_dirty |= uint16_t(1u << slot);
                }
            }
            if (m == kPushBeginEnd) {
                if (!v) {
                    EmitDraws(*this, sink);
                    Reset();
                } else {
                    if (prim) {
                        EmitDraws(*this, sink);
                        Reset();
                    }
                    prim = v;
                }
            } else if (prim && m == kPushInlineArray) {
                inline_words.push_back(v);
            } else if (prim && m == kPushElement16) {
                indices.push_back(v & 0xFFFF);
                indices.push_back(v >> 16);
            } else if (prim && m == kPushElement32) {
                indices.push_back(v);
            } else if (prim && m == kPushDrawArrays) {
                arrays.push_back({v & 0xFFFFFF, (v >> 24) + 1});
            }
            sink.OnMethod(m, v);
        }
    }
    return p;
}

bool CanDrainPush(uint32_t walk, uint32_t end, uint32_t scratch, uint32_t scratch_size) {
    if (!walk || !end || end <= walk || end - walk > kMaxPushWalk) return false;
    bool walk_scratch = InPushBuffer(walk, scratch, scratch_size);
    bool end_scratch = InPushBuffer(end, scratch, scratch_size);
    if (walk_scratch || end_scratch) return walk_scratch && end_scratch;
    return true;
}

}  // namespace d3d
