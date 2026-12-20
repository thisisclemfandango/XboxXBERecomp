#pragma once
#include <cstdint>
#include <cstdio>

#include "gpu/state.h"
#include "gpu/vertex.h"

namespace gpu {

// first 4 vertices the draw consumes, in draw order, after DXGI read and VertexDecode
// out[v][r][4]; returns how many of those vertices could be read
uint32_t DecodeCaptureVertices(const Assembled& a, float out[4][16][4]);

void WriteCaptureDrawFields(FILE* f, const State& s, uint64_t vkey);
void WriteCaptureDrawInputs(FILE* f, const State& s, const Assembled& a);

}  // namespace gpu
