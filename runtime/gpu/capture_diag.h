#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>

#include "gpu/state.h"
#include "gpu/vertex.h"

namespace gpu {

// first 4 vertices the draw consumes, in draw order, after DXGI read and VertexDecode
// out[v][r][4]; returns how many of those vertices could be read
uint32_t DecodeCaptureVertices(const Assembled& a, float out[4][16][4]);

void WriteCaptureDrawFields(FILE* f, const State& s, uint64_t vkey);
void WriteCaptureDrawInputs(FILE* f, const State& s, const Assembled& a);

struct CaptureDiff {
    uint32_t changed = 0;
    uint32_t pixels = 0;
    int x0 = 0;
    int y0 = 0;
    int x1 = -1;
    int y1 = -1;
    double mean_abs = 0;
};
CaptureDiff DiffCapturePixels(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, uint32_t w,
                              uint32_t h);
void WriteCaptureDiff(FILE* f, uint32_t draw, const CaptureDiff& d);

}  // namespace gpu
