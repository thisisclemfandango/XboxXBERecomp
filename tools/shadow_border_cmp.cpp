// Reversed-depth shadow SampleCmp with D3DTADDRESS_BORDER.
// Compile on Windows:
//   clang++ -std=c++20 -O2 tools/shadow_border_cmp.cpp -o shadow_border_cmp.exe
//     -ld3d11 -ld3d12 -ldxgi -ld3dcompiler -ldxguid
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

int g_fails = 0;
int g_checks = 0;

void Check(bool ok, const char* what) {
    g_checks++;
    if (!ok) {
        g_fails++;
        std::printf("FAIL %s\n", what);
    } else {
        std::printf("ok   %s\n", what);
    }
}

void CheckNear(float got, float want, const char* what) {
    g_checks++;
    if (std::fabs(got - want) > 0.01f) {
        g_fails++;
        std::printf("FAIL %s (got %.4f want %.4f)\n", what, got, want);
    } else {
        std::printf("ok   %s (%.4f)\n", what, got);
    }
}

// Vulkan StageSampler classifies the reversed RGB the same way BorderColor() does
enum BorderKind { kTransparentBlack, kOpaqueBlack, kOpaqueWhite, kCustom };

BorderKind ClassifyBorder(const float c[4]) {
    bool black = c[0] == 0 && c[1] == 0 && c[2] == 0;
    bool white = c[0] == 1 && c[1] == 1 && c[2] == 1;
    if (black && c[3] == 0) return kTransparentBlack;
    if (black && c[3] == 1) return kOpaqueBlack;
    if (white && c[3] == 1) return kOpaqueWhite;
    return kCustom;
}

void ReverseShadowBorder(float c[4]) {
    c[0] = 1.0f - c[0];
    c[1] = 1.0f - c[1];
    c[2] = 1.0f - c[2];
}

const char* kCmpHlsl = R"(
Texture2D<float> tex : register(t0);
SamplerComparisonState smp : register(s0);
cbuffer C : register(b0) { float4 p; }
float4 main(float4 pos : SV_Position) : SV_Target {
    return tex.SampleCmpLevelZero(smp, p.xy, p.z).xxxx;
}
)";

const char* kColourHlsl = R"(
Texture2D<float4> tex : register(t0);
SamplerState smp : register(s0);
cbuffer C : register(b0) { float4 p; }
float4 main(float4 pos : SV_Position) : SV_Target {
    return tex.SampleLevel(smp, p.xy, 0);
}
)";

ComPtr<ID3DBlob> Compile(const char* src, const char* entry, const char* target) {
    ComPtr<ID3DBlob> blob, err;
    HRESULT hr = D3DCompile(src, std::strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, &blob, &err);
    if (FAILED(hr)) {
        std::printf("shader compile failed: %s\n", err ? (const char*)err->GetBufferPointer() : "unknown");
        return nullptr;
    }
    return blob;
}

// 2x2 reversed depth: every texel stores 1 - 0.4 = 0.6
constexpr float kStored = 0.6f;
constexpr float kInsideUv = 0.5f;
constexpr float kOutsideUv = 1.5f;
constexpr float kNearRef = 0.7f;  // 1 - 0.3, closer than stored 0.4
constexpr float kFarRef = 0.5f;   // 1 - 0.5, farther than stored 0.4

// ---------- D3D11 ----------

struct D3D11Ctx {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11ShaderResourceView> depth_srv;
    ComPtr<ID3D11Texture2D> colour;
    ComPtr<ID3D11ShaderResourceView> colour_srv;
    ComPtr<ID3D11Texture2D> rt;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Texture2D> staging;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> cmp_ps;
    ComPtr<ID3D11PixelShader> colour_ps;
    ComPtr<ID3D11Buffer> cb;
};

bool InitD3D11(D3D11Ctx& g) {
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &g.dev,
                                   &fl, &g.ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &g.dev, &fl,
                               &g.ctx);
    }
    if (FAILED(hr)) {
        std::printf("D3D11CreateDevice failed 0x%08lx\n", hr);
        return false;
    }
    std::printf("D3D11 feature level 0x%x\n", fl);

    float depth_px[4] = {kStored, kStored, kStored, kStored};
    D3D11_TEXTURE2D_DESC td{};
    td.Width = td.Height = 2;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{depth_px, 2 * sizeof(float), 0};
    if (FAILED(g.dev->CreateTexture2D(&td, &init, &g.depth))) return false;
    if (FAILED(g.dev->CreateShaderResourceView(g.depth.Get(), nullptr, &g.depth_srv))) return false;

    float colour_px[16] = {0.25f, 0.25f, 0.25f, 1, 0.25f, 0.25f, 0.25f, 1,
                           0.25f, 0.25f, 0.25f, 1, 0.25f, 0.25f, 0.25f, 1};
    td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    init = {colour_px, 2 * 4 * sizeof(float), 0};
    if (FAILED(g.dev->CreateTexture2D(&td, &init, &g.colour))) return false;
    if (FAILED(g.dev->CreateShaderResourceView(g.colour.Get(), nullptr, &g.colour_srv))) return false;

    td.Width = td.Height = 1;
    td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.rt))) return false;
    if (FAILED(g.dev->CreateRenderTargetView(g.rt.Get(), nullptr, &g.rtv))) return false;
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.staging))) return false;

    auto vsb = Compile("float4 main(uint id : SV_VertexID) : SV_Position {"
                       " float2 t = float2((id << 1) & 2, id & 2);"
                       " return float4(t * float2(2, -2) + float2(-1, 1), 0, 1); }",
                       "main", "vs_5_0");
    auto cps = Compile(kCmpHlsl, "main", "ps_5_0");
    auto sps = Compile(kColourHlsl, "main", "ps_5_0");
    if (!vsb || !cps || !sps) return false;
    if (FAILED(g.dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &g.vs))) return false;
    if (FAILED(g.dev->CreatePixelShader(cps->GetBufferPointer(), cps->GetBufferSize(), nullptr, &g.cmp_ps))) return false;
    if (FAILED(g.dev->CreatePixelShader(sps->GetBufferPointer(), sps->GetBufferSize(), nullptr, &g.colour_ps)))
        return false;

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = 16;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(g.dev->CreateBuffer(&bd, nullptr, &g.cb))) return false;
    return true;
}

float DrawD3D11(D3D11Ctx& g, ID3D11SamplerState* smp, ID3D11ShaderResourceView* srv, ID3D11PixelShader* ps, float u,
                float v, float ref) {
    float cb[4] = {u, v, ref, 0};
    g.ctx->UpdateSubresource(g.cb.Get(), 0, nullptr, cb, 0, 0);
    ID3D11RenderTargetView* rtv = g.rtv.Get();
    g.ctx->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp{0, 0, 1, 1, 0, 1};
    g.ctx->RSSetViewports(1, &vp);
    g.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.ctx->VSSetShader(g.vs.Get(), nullptr, 0);
    g.ctx->PSSetShader(ps, nullptr, 0);
    ID3D11Buffer* cbs = g.cb.Get();
    g.ctx->PSSetConstantBuffers(0, 1, &cbs);
    g.ctx->PSSetShaderResources(0, 1, &srv);
    g.ctx->PSSetSamplers(0, 1, &smp);
    g.ctx->Draw(3, 0);
    g.ctx->CopyResource(g.staging.Get(), g.rt.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(g.ctx->Map(g.staging.Get(), 0, D3D11_MAP_READ, 0, &map))) return -1;
    float r = static_cast<float*>(map.pData)[0];
    g.ctx->Unmap(g.staging.Get(), 0);
    ID3D11ShaderResourceView* none = nullptr;
    g.ctx->PSSetShaderResources(0, 1, &none);
    return r;
}

ComPtr<ID3D11SamplerState> CmpSampler11(D3D11Ctx& g, D3D11_COMPARISON_FUNC cmp, float border) {
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.ComparisonFunc = cmp;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = border;
    sd.BorderColor[3] = 1;
    ComPtr<ID3D11SamplerState> s;
    g.dev->CreateSamplerState(&sd, &s);
    return s;
}

ComPtr<ID3D11SamplerState> ColourSampler11(D3D11Ctx& g, float border) {
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = border;
    sd.BorderColor[3] = 1;
    ComPtr<ID3D11SamplerState> s;
    g.dev->CreateSamplerState(&sd, &s);
    return s;
}

void RunD3D11() {
    D3D11Ctx g;
    if (!InitD3D11(g)) {
        Check(false, "D3D11 init");
        return;
    }
    Check(true, "D3D11 init");

    auto ge_fixed = CmpSampler11(g, D3D11_COMPARISON_GREATER_EQUAL, 0.0f);  // Xbox 1 reversed
    auto le_fixed = CmpSampler11(g, D3D11_COMPARISON_LESS_EQUAL, 1.0f);     // Xbox 0 reversed
    auto ge_bug = CmpSampler11(g, D3D11_COMPARISON_GREATER_EQUAL, 1.0f);
    auto le_bug = CmpSampler11(g, D3D11_COMPARISON_LESS_EQUAL, 0.0f);

    CheckNear(DrawD3D11(g, ge_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kInsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D11 GEQUAL in-bounds near is lit");
    CheckNear(DrawD3D11(g, ge_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kInsideUv, kInsideUv, kFarRef), 0.0f,
              "D3D11 GEQUAL in-bounds far is shadowed");
    CheckNear(DrawD3D11(g, le_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kInsideUv, kInsideUv, kFarRef), 1.0f,
              "D3D11 LEQUAL in-bounds far is lit");
    CheckNear(DrawD3D11(g, le_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kInsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D11 LEQUAL in-bounds near is shadowed");

    CheckNear(DrawD3D11(g, ge_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D11 GEQUAL BORDER reversed Xbox 1 is lit outside");
    CheckNear(DrawD3D11(g, le_fixed.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D11 LEQUAL BORDER reversed Xbox 0 is lit outside");
    CheckNear(DrawD3D11(g, ge_bug.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D11 GEQUAL BORDER unreversed Xbox 1 is shadowed outside");
    CheckNear(DrawD3D11(g, le_bug.Get(), g.depth_srv.Get(), g.cmp_ps.Get(), kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D11 LEQUAL BORDER unreversed Xbox 0 is shadowed outside");

    auto colour = ColourSampler11(g, 1.0f);
    CheckNear(DrawD3D11(g, colour.Get(), g.colour_srv.Get(), g.colour_ps.Get(), kOutsideUv, kInsideUv, 0), 1.0f,
              "D3D11 non-shadow BORDER colour keeps Xbox border 1");
}

// ---------- D3D12 ----------

struct D3D12Ctx {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    HANDLE event = nullptr;
    UINT64 fence_value = 0;
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    ComPtr<ID3D12DescriptorHeap> smp_heap;
    UINT srv_inc = 0;
    UINT smp_inc = 0;
    ComPtr<ID3D12Resource> depth;
    ComPtr<ID3D12Resource> colour;
    ComPtr<ID3D12Resource> rt;
    ComPtr<ID3D12Resource> readback;
    ComPtr<ID3D12Resource> upload_depth;
    ComPtr<ID3D12Resource> upload_colour;
    ComPtr<ID3D12RootSignature> rootsig;
    ComPtr<ID3D12PipelineState> cmp_pso;
    ComPtr<ID3D12PipelineState> colour_pso;
    UINT rt_row_pitch = 0;
};

void WaitD3D12(D3D12Ctx& g) {
    g.fence_value++;
    g.queue->Signal(g.fence.Get(), g.fence_value);
    if (g.fence->GetCompletedValue() < g.fence_value) {
        g.fence->SetEventOnCompletion(g.fence_value, g.event);
        WaitForSingleObject(g.event, INFINITE);
    }
}

D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE t) {
    D3D12_HEAP_PROPERTIES h{};
    h.Type = t;
    return h;
}

D3D12_RESOURCE_DESC Tex2D(DXGI_FORMAT fmt, UINT w, UINT h, D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Flags = flags;
    return d;
}

bool InitD3D12(D3D12Ctx& g) {
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g.dev));
    if (FAILED(hr)) {
        ComPtr<IDXGIAdapter> warp;
        if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)))) return false;
        hr = D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g.dev));
    }
    if (FAILED(hr)) {
        std::printf("D3D12CreateDevice failed 0x%08lx\n", hr);
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(g.dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&g.queue)))) return false;
    if (FAILED(g.dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g.alloc)))) return false;
    if (FAILED(g.dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc.Get(), nullptr, IID_PPV_ARGS(&g.list))))
        return false;
    if (FAILED(g.dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)))) return false;
    g.event = CreateEvent(nullptr, FALSE, FALSE, nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    if (FAILED(g.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.rtv_heap)))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = 2;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.srv_heap)))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    hd.NumDescriptors = 8;
    if (FAILED(g.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.smp_heap)))) return false;
    g.srv_inc = g.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g.smp_inc = g.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);

    auto default_heap = Heap(D3D12_HEAP_TYPE_DEFAULT);
    auto upload_heap = Heap(D3D12_HEAP_TYPE_UPLOAD);
    auto readback_heap = Heap(D3D12_HEAP_TYPE_READBACK);

    auto depth_desc = Tex2D(DXGI_FORMAT_R32_FLOAT, 2, 2, D3D12_RESOURCE_FLAG_NONE);
    if (FAILED(g.dev->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &depth_desc,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g.depth))))
        return false;
    auto colour_desc = Tex2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 2, D3D12_RESOURCE_FLAG_NONE);
    if (FAILED(g.dev->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &colour_desc,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g.colour))))
        return false;
    auto rt_desc = Tex2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    D3D12_CLEAR_VALUE cv{};
    cv.Format = rt_desc.Format;
    if (FAILED(g.dev->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &rt_desc,
                                              D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g.rt))))
        return false;
    g.dev->CreateRenderTargetView(g.rt.Get(), nullptr, g.rtv_heap->GetCPUDescriptorHandleForHeapStart());

    UINT64 depth_upload = 0, colour_upload = 0, rt_read = 0;
    g.dev->GetCopyableFootprints(&depth_desc, 0, 1, 0, nullptr, nullptr, nullptr, &depth_upload);
    g.dev->GetCopyableFootprints(&colour_desc, 0, 1, 0, nullptr, nullptr, nullptr, &colour_upload);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT rt_fp{};
    UINT rt_rows = 0;
    UINT64 rt_row_size = 0;
    g.dev->GetCopyableFootprints(&rt_desc, 0, 1, 0, &rt_fp, &rt_rows, &rt_row_size, &rt_read);
    g.rt_row_pitch = rt_fp.Footprint.RowPitch;

    D3D12_RESOURCE_DESC buf{};
    buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buf.Width = depth_upload;
    buf.Height = 1;
    buf.DepthOrArraySize = 1;
    buf.MipLevels = 1;
    buf.SampleDesc.Count = 1;
    buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g.dev->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &buf, D3D12_RESOURCE_STATE_GENERIC_READ,
                                              nullptr, IID_PPV_ARGS(&g.upload_depth))))
        return false;
    buf.Width = colour_upload;
    if (FAILED(g.dev->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &buf, D3D12_RESOURCE_STATE_GENERIC_READ,
                                              nullptr, IID_PPV_ARGS(&g.upload_colour))))
        return false;
    buf.Width = rt_read;
    if (FAILED(g.dev->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE, &buf, D3D12_RESOURCE_STATE_COPY_DEST,
                                              nullptr, IID_PPV_ARGS(&g.readback))))
        return false;

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT depth_fp{}, colour_fp{};
    UINT rows = 0;
    UINT64 row_size = 0, total = 0;
    g.dev->GetCopyableFootprints(&depth_desc, 0, 1, 0, &depth_fp, &rows, &row_size, &total);
    uint8_t* mapped = nullptr;
    g.upload_depth->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (UINT y = 0; y < 2; y++) {
        float* row = reinterpret_cast<float*>(mapped + depth_fp.Offset + y * depth_fp.Footprint.RowPitch);
        row[0] = row[1] = kStored;
    }
    g.upload_depth->Unmap(0, nullptr);

    g.dev->GetCopyableFootprints(&colour_desc, 0, 1, 0, &colour_fp, &rows, &row_size, &total);
    g.upload_colour->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (UINT y = 0; y < 2; y++) {
        float* row = reinterpret_cast<float*>(mapped + colour_fp.Offset + y * colour_fp.Footprint.RowPitch);
        for (int x = 0; x < 2; x++) {
            row[x * 4 + 0] = row[x * 4 + 1] = row[x * 4 + 2] = 0.25f;
            row[x * 4 + 3] = 1;
        }
    }
    g.upload_colour->Unmap(0, nullptr);

    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = g.depth.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.pResource = g.upload_depth.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint = depth_fp;
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    dst.pResource = g.colour.Get();
    src.pResource = g.upload_colour.Get();
    src.PlacedFootprint = colour_fp;
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

    D3D12_RESOURCE_BARRIER barriers[2]{};
    barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition = {g.depth.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[1].Transition = {g.colour.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    g.list->ResourceBarrier(2, barriers);

    D3D12_CPU_DESCRIPTOR_HANDLE srv = g.srv_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R32_FLOAT;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    g.dev->CreateShaderResourceView(g.depth.Get(), &sv, srv);
    srv.ptr += g.srv_inc;
    sv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    g.dev->CreateShaderResourceView(g.colour.Get(), &sv, srv);

    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = 1;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    ranges[1].NumDescriptors = 1;
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = 4;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &ranges[0];
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &ranges[1];
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rd{};
    rd.NumParameters = 3;
    rd.pParameters = params;
    rd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> sig, err;
    if (FAILED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        std::printf("root signature: %s\n", err ? (const char*)err->GetBufferPointer() : "fail");
        return false;
    }
    if (FAILED(g.dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&g.rootsig))))
        return false;

    auto vsb = Compile("float4 main(uint id : SV_VertexID) : SV_Position {"
                       " float2 t = float2((id << 1) & 2, id & 2);"
                       " return float4(t * float2(2, -2) + float2(-1, 1), 0, 1); }",
                       "main", "vs_5_0");
    auto cps = Compile(kCmpHlsl, "main", "ps_5_0");
    auto sps = Compile(kColourHlsl, "main", "ps_5_0");
    if (!vsb || !cps || !sps) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = g.rootsig.Get();
    pd.VS = {vsb->GetBufferPointer(), vsb->GetBufferSize()};
    pd.PS = {cps->GetBufferPointer(), cps->GetBufferSize()};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
    pd.SampleDesc.Count = 1;
    if (FAILED(g.dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g.cmp_pso)))) return false;
    pd.PS = {sps->GetBufferPointer(), sps->GetBufferSize()};
    if (FAILED(g.dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g.colour_pso)))) return false;

    g.list->Close();
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitD3D12(g);
    g.alloc->Reset();
    g.list->Reset(g.alloc.Get(), nullptr);
    return true;
}

void CreateCmpSampler12(D3D12Ctx& g, UINT slot, D3D12_COMPARISON_FUNC cmp, float border) {
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    sd.ComparisonFunc = cmp;
    sd.MaxLOD = D3D12_FLOAT32_MAX;
    sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = border;
    sd.BorderColor[3] = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE h = g.smp_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += SIZE_T(slot) * g.smp_inc;
    g.dev->CreateSampler(&sd, h);
}

void CreateColourSampler12(D3D12Ctx& g, UINT slot, float border) {
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    sd.MaxLOD = D3D12_FLOAT32_MAX;
    sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = border;
    sd.BorderColor[3] = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE h = g.smp_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += SIZE_T(slot) * g.smp_inc;
    g.dev->CreateSampler(&sd, h);
}

float DrawD3D12(D3D12Ctx& g, UINT srv_slot, UINT smp_slot, ID3D12PipelineState* pso, float u, float v, float ref) {
    D3D12_RESOURCE_BARRIER to_rt{};
    to_rt.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    to_rt.Transition = {g.rt.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE,
                        D3D12_RESOURCE_STATE_RENDER_TARGET};
    // first draw: RT is already RENDER_TARGET
    static bool first = true;
    if (!first) g.list->ResourceBarrier(1, &to_rt);
    first = false;

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = g.rtv_heap->GetCPUDescriptorHandleForHeapStart();
    g.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    D3D12_VIEWPORT vp{0, 0, 1, 1, 0, 1};
    D3D12_RECT sc{0, 0, 1, 1};
    g.list->RSSetViewports(1, &vp);
    g.list->RSSetScissorRects(1, &sc);
    g.list->SetGraphicsRootSignature(g.rootsig.Get());
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap.Get(), g.smp_heap.Get()};
    g.list->SetDescriptorHeaps(2, heaps);
    float cb[4] = {u, v, ref, 0};
    g.list->SetGraphicsRoot32BitConstants(0, 4, cb, 0);
    D3D12_GPU_DESCRIPTOR_HANDLE srv = g.srv_heap->GetGPUDescriptorHandleForHeapStart();
    srv.ptr += UINT64(srv_slot) * g.srv_inc;
    D3D12_GPU_DESCRIPTOR_HANDLE smp = g.smp_heap->GetGPUDescriptorHandleForHeapStart();
    smp.ptr += UINT64(smp_slot) * g.smp_inc;
    g.list->SetGraphicsRootDescriptorTable(1, srv);
    g.list->SetGraphicsRootDescriptorTable(2, smp);
    g.list->SetPipelineState(pso);
    g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->DrawInstanced(3, 1, 0, 0);

    D3D12_RESOURCE_BARRIER to_copy{};
    to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    to_copy.Transition = {g.rt.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_RENDER_TARGET,
                          D3D12_RESOURCE_STATE_COPY_SOURCE};
    g.list->ResourceBarrier(1, &to_copy);

    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = g.readback.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    dst.PlacedFootprint.Footprint.Width = 1;
    dst.PlacedFootprint.Footprint.Height = 1;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = g.rt_row_pitch;
    src.pResource = g.rt.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    g.list->Close();
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitD3D12(g);
    g.alloc->Reset();
    g.list->Reset(g.alloc.Get(), nullptr);

    float* mapped = nullptr;
    D3D12_RANGE range{0, sizeof(float) * 4};
    g.readback->Map(0, &range, reinterpret_cast<void**>(&mapped));
    float r = mapped[0];
    D3D12_RANGE written{0, 0};
    g.readback->Unmap(0, &written);
    return r;
}

void RunD3D12() {
    D3D12Ctx g;
    if (!InitD3D12(g)) {
        Check(false, "D3D12 init");
        return;
    }
    Check(true, "D3D12 init");
    CreateCmpSampler12(g, 0, D3D12_COMPARISON_FUNC_GREATER_EQUAL, 0.0f);
    CreateCmpSampler12(g, 1, D3D12_COMPARISON_FUNC_LESS_EQUAL, 1.0f);
    CreateCmpSampler12(g, 2, D3D12_COMPARISON_FUNC_GREATER_EQUAL, 1.0f);
    CreateCmpSampler12(g, 3, D3D12_COMPARISON_FUNC_LESS_EQUAL, 0.0f);
    CreateColourSampler12(g, 4, 1.0f);

    CheckNear(DrawD3D12(g, 0, 0, g.cmp_pso.Get(), kInsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D12 GEQUAL in-bounds near is lit");
    CheckNear(DrawD3D12(g, 0, 0, g.cmp_pso.Get(), kInsideUv, kInsideUv, kFarRef), 0.0f,
              "D3D12 GEQUAL in-bounds far is shadowed");
    CheckNear(DrawD3D12(g, 0, 1, g.cmp_pso.Get(), kInsideUv, kInsideUv, kFarRef), 1.0f,
              "D3D12 LEQUAL in-bounds far is lit");
    CheckNear(DrawD3D12(g, 0, 1, g.cmp_pso.Get(), kInsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D12 LEQUAL in-bounds near is shadowed");

    CheckNear(DrawD3D12(g, 0, 0, g.cmp_pso.Get(), kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D12 GEQUAL BORDER reversed Xbox 1 is lit outside");
    CheckNear(DrawD3D12(g, 0, 1, g.cmp_pso.Get(), kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "D3D12 LEQUAL BORDER reversed Xbox 0 is lit outside");
    CheckNear(DrawD3D12(g, 0, 2, g.cmp_pso.Get(), kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D12 GEQUAL BORDER unreversed Xbox 1 is shadowed outside");
    CheckNear(DrawD3D12(g, 0, 3, g.cmp_pso.Get(), kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "D3D12 LEQUAL BORDER unreversed Xbox 0 is shadowed outside");

    CheckNear(DrawD3D12(g, 1, 4, g.colour_pso.Get(), kOutsideUv, kInsideUv, 0), 1.0f,
              "D3D12 non-shadow BORDER colour keeps Xbox border 1");
    if (g.event) CloseHandle(g.event);
}

void RunBorderClassify() {
    float gequal[4] = {1, 1, 1, 1};  // Xbox border 1
    ReverseShadowBorder(gequal);
    Check(ClassifyBorder(gequal) == kOpaqueBlack, "Vulkan reversed Xbox border 1 classifies as opaque black");
    float lequal[4] = {0, 0, 0, 1};  // Xbox border 0
    ReverseShadowBorder(lequal);
    Check(ClassifyBorder(lequal) == kOpaqueWhite, "Vulkan reversed Xbox border 0 classifies as opaque white");
    float colour[4] = {1, 1, 1, 1};
    Check(ClassifyBorder(colour) == kOpaqueWhite, "Vulkan non-shadow border 1 stays opaque white");
}

}  // namespace

int main() {
    RunBorderClassify();
    RunD3D11();
    RunD3D12();
    std::printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
