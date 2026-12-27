// Vulkan reversed-depth shadow SampleCmp with clamp-to-border.
// Compile on Windows with Vulkan headers:
//   clang++ -std=c++20 -O2 tools/shadow_border_cmp_vk.cpp -o shadow_border_cmp_vk.exe -lvulkan-1
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_fails = 0;
int g_checks = 0;

void Check(bool ok, const char* what) {
    g_checks++;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_fails++;
}

void CheckNear(float got, float want, const char* what) {
    g_checks++;
    bool ok = std::fabs(got - want) <= 0.01f;
    if (!ok) {
        g_fails++;
        std::printf("FAIL %s (got %.4f want %.4f)\n", what, got, want);
    } else {
        std::printf("ok   %s (%.4f)\n", what, got);
    }
}

constexpr float kStored = 0.6f;
constexpr float kInsideUv = 0.5f;
constexpr float kOutsideUv = 1.5f;
constexpr float kNearRef = 0.7f;
constexpr float kFarRef = 0.5f;

const char* kCmpHlsl = R"(
Texture2D<float> tex : register(t0);
SamplerComparisonState smp : register(s0);
RWStructuredBuffer<float> outb : register(u0);
cbuffer C : register(b0) { float4 p; }
[numthreads(1,1,1)]
void main() { outb[0] = tex.SampleCmpLevelZero(smp, p.xy, p.z); }
)";

const char* kColourHlsl = R"(
Texture2D<float4> tex : register(t0);
SamplerState smp : register(s0);
RWStructuredBuffer<float> outb : register(u0);
cbuffer C : register(b0) { float4 p; }
[numthreads(1,1,1)]
void main() { outb[0] = tex.SampleLevel(smp, p.xy, 0).r; }
)";

bool RunCmd(const std::wstring& cmd) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

bool CompileSpirv(const char* hlsl, const wchar_t* out_path) {
    wchar_t tmp[MAX_PATH], src[MAX_PATH], dxc[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    swprintf_s(src, L"%sshadow_border_shader.hlsl", tmp);
    FILE* f = nullptr;
    _wfopen_s(&f, src, L"wb");
    if (!f) return false;
    fwrite(hlsl, 1, std::strlen(hlsl), f);
    fclose(f);
    const wchar_t* dxc_env = _wgetenv(L"DXC");
    wcsncpy_s(dxc, dxc_env ? dxc_env : L"dxc.exe", _TRUNCATE);
    wchar_t cmd[2048];
    swprintf_s(cmd,
               L"\"%s\" -T cs_6_0 -E main -spirv -fspv-target-env=vulkan1.1 "
               L"-fvk-b-shift 0 0 -fvk-t-shift 1 0 -fvk-s-shift 2 0 -fvk-u-shift 3 0 -Fo \"%s\" \"%s\"",
               dxc, out_path, src);
    return RunCmd(cmd);
}

std::vector<uint32_t> LoadSpirv(const wchar_t* path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
    std::vector<uint32_t> words(bytes.size() / 4);
    if (!bytes.empty()) std::memcpy(words.data(), bytes.data(), words.size() * 4);
    return words;
}

uint32_t FindMemory(VkPhysicalDevice phys, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    }
    return ~0u;
}

struct Buf {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

struct Img {
    VkImage img = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

struct Ctx {
    VkInstance inst{};
    VkPhysicalDevice phys{};
    VkDevice dev{};
    VkQueue queue{};
    uint32_t qfam = 0;
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkDescriptorSetLayout dsl{};
    VkPipelineLayout pll{};
    VkDescriptorPool dp{};
    VkDescriptorSet set{};
    VkShaderModule cmp_sm{};
    VkShaderModule col_sm{};
    VkPipeline cmp_pso{};
    VkPipeline col_pso{};
    Img depth{};
    Img colour{};
    Buf staging{};
    Buf ubo{};
    Buf out{};
    VkSampler cmp_samp[4]{};
    VkSampler col_samp{};
};

bool MakeBuffer(Ctx& g, VkDeviceSize size, VkBufferUsageFlags usage, Buf& b) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(g.dev, &bi, nullptr, &b.buf) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(g.dev, b.buf, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = FindMemory(g.phys, req.memoryTypeBits,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g.dev, &ai, nullptr, &b.mem) != VK_SUCCESS) return false;
    if (vkBindBufferMemory(g.dev, b.buf, b.mem, 0) != VK_SUCCESS) return false;
    return vkMapMemory(g.dev, b.mem, 0, size, 0, &b.mapped) == VK_SUCCESS;
}

bool MakeImage(Ctx& g, VkFormat fmt, Img& im) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent = {2, 2, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (vkCreateImage(g.dev, &ii, nullptr, &im.img) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(g.dev, im.img, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = FindMemory(g.phys, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == ~0u)
        ai.memoryTypeIndex =
            FindMemory(g.phys, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g.dev, &ai, nullptr, &im.mem) != VK_SUCCESS) return false;
    if (vkBindImageMemory(g.dev, im.img, im.mem, 0) != VK_SUCCESS) return false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im.img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return vkCreateImageView(g.dev, &vi, nullptr, &im.view) == VK_SUCCESS;
}

void Barrier(Ctx& g, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(g.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
}

bool Submit(Ctx& g) {
    if (vkEndCommandBuffer(g.cmd) != VK_SUCCESS) return false;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &g.cmd;
    if (vkQueueSubmit(g.queue, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) return false;
    return vkQueueWaitIdle(g.queue) == VK_SUCCESS;
}

bool Begin(Ctx& g) {
    vkResetCommandBuffer(g.cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return vkBeginCommandBuffer(g.cmd, &bi) == VK_SUCCESS;
}

VkSampler MakeSampler(Ctx& g, bool compare, VkCompareOp op, VkBorderColor border) {
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    si.compareEnable = compare ? VK_TRUE : VK_FALSE;
    si.compareOp = op;
    si.maxLod = 0;
    si.borderColor = border;
    VkSampler s{};
    vkCreateSampler(g.dev, &si, nullptr, &s);
    return s;
}

bool Init(Ctx& g) {
    wchar_t tmp[MAX_PATH], cmp_spv[MAX_PATH], col_spv[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    swprintf_s(cmp_spv, L"%sshadow_cmp.spv", tmp);
    swprintf_s(col_spv, L"%sshadow_col.spv", tmp);
    if (!CompileSpirv(kCmpHlsl, cmp_spv) || !CompileSpirv(kColourHlsl, col_spv)) {
        std::printf("SPIR-V compile failed; set DXC to dxc.exe\n");
        return false;
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (vkCreateInstance(&ici, nullptr, &g.inst) != VK_SUCCESS) return false;
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(g.inst, &n, nullptr);
    if (!n) return false;
    std::vector<VkPhysicalDevice> phys(n);
    vkEnumeratePhysicalDevices(g.inst, &n, phys.data());
    g.phys = phys[0];
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(g.phys, &props);
    std::printf("Vulkan device %s\n", props.deviceName);

    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g.phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(g.phys, &qn, qf.data());
    for (uint32_t i = 0; i < qn; i++) {
        if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
            g.qfam = i;
            break;
        }
    }
    float prio = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = g.qfam;
    qi.queueCount = 1;
    qi.pQueuePriorities = &prio;
    VkPhysicalDeviceFeatures feat{};
    feat.shaderStorageImageWriteWithoutFormat = VK_FALSE;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    if (vkCreateDevice(g.phys, &di, nullptr, &g.dev) != VK_SUCCESS) return false;
    vkGetDeviceQueue(g.dev, g.qfam, 0, &g.queue);

    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = g.qfam;
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(g.dev, &pi, nullptr, &g.pool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbi.commandPool = g.pool;
    cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbi.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(g.dev, &cbi, &g.cmd) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding binds[4] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 4;
    li.pBindings = binds;
    if (vkCreateDescriptorSetLayout(g.dev, &li, nullptr, &g.dsl) != VK_SUCCESS) return false;
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &g.dsl;
    if (vkCreatePipelineLayout(g.dev, &pli, nullptr, &g.pll) != VK_SUCCESS) return false;

    auto spirv_cmp = LoadSpirv(cmp_spv);
    auto spirv_col = LoadSpirv(col_spv);
    if (spirv_cmp.empty() || spirv_col.empty()) return false;
    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = spirv_cmp.size() * 4;
    smi.pCode = spirv_cmp.data();
    if (vkCreateShaderModule(g.dev, &smi, nullptr, &g.cmp_sm) != VK_SUCCESS) return false;
    smi.codeSize = spirv_col.size() * 4;
    smi.pCode = spirv_col.data();
    if (vkCreateShaderModule(g.dev, &smi, nullptr, &g.col_sm) != VK_SUCCESS) return false;

    auto make_pso = [&](VkShaderModule sm, VkPipeline& pso) {
        VkPipelineShaderStageCreateInfo st{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        st.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        st.module = sm;
        st.pName = "main";
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = st;
        ci.layout = g.pll;
        return vkCreateComputePipelines(g.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pso) == VK_SUCCESS;
    };
    if (!make_pso(g.cmp_sm, g.cmp_pso) || !make_pso(g.col_sm, g.col_pso)) return false;

    if (!MakeImage(g, VK_FORMAT_R32_SFLOAT, g.depth) || !MakeImage(g, VK_FORMAT_R32G32B32A32_SFLOAT, g.colour))
        return false;
    if (!MakeBuffer(g, 256, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, g.staging)) return false;
    if (!MakeBuffer(g, 16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, g.ubo)) return false;
    if (!MakeBuffer(g, 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, g.out)) return false;

    float* depth_px = static_cast<float*>(g.staging.mapped);
    depth_px[0] = depth_px[1] = depth_px[2] = depth_px[3] = kStored;
    if (!Begin(g)) return false;
    Barrier(g, g.depth.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {2, 2, 1};
    vkCmdCopyBufferToImage(g.cmd, g.staging.buf, g.depth.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Barrier(g, g.depth.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    if (!Submit(g)) return false;

    float* col_px = static_cast<float*>(g.staging.mapped);
    for (int i = 0; i < 4; i++) {
        col_px[i * 4 + 0] = col_px[i * 4 + 1] = col_px[i * 4 + 2] = 0.25f;
        col_px[i * 4 + 3] = 1;
    }
    if (!Begin(g)) return false;
    Barrier(g, g.colour.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(g.cmd, g.staging.buf, g.colour.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Barrier(g, g.colour.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    if (!Submit(g)) return false;

    // reversed Xbox 1 -> opaque black; reversed Xbox 0 -> opaque white
    g.cmp_samp[0] = MakeSampler(g, true, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK);
    g.cmp_samp[1] = MakeSampler(g, true, VK_COMPARE_OP_LESS_OR_EQUAL, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
    g.cmp_samp[2] = MakeSampler(g, true, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
    g.cmp_samp[3] = MakeSampler(g, true, VK_COMPARE_OP_LESS_OR_EQUAL, VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK);
    g.col_samp = MakeSampler(g, false, VK_COMPARE_OP_NEVER, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);

    VkDescriptorPoolSize sizes[4] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    };
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 1;
    dpi.poolSizeCount = 4;
    dpi.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(g.dev, &dpi, nullptr, &g.dp) != VK_SUCCESS) return false;
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = g.dp;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &g.dsl;
    if (vkAllocateDescriptorSets(g.dev, &dai, &g.set) != VK_SUCCESS) return false;
    return true;
}

float Dispatch(Ctx& g, VkPipeline pso, VkImageView view, VkSampler sampler, float u, float v, float ref) {
    float cb[4] = {u, v, ref, 0};
    std::memcpy(g.ubo.mapped, cb, sizeof(cb));
    *static_cast<float*>(g.out.mapped) = -1;

    VkDescriptorBufferInfo ubo{g.ubo.buf, 0, 16};
    VkDescriptorImageInfo img{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo smp{sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    VkDescriptorBufferInfo out{g.out.buf, 0, 4};
    VkWriteDescriptorSet writes[4]{};
    writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g.set, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                 nullptr, &ubo, nullptr};
    writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g.set, 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &img,
                 nullptr, nullptr};
    writes[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g.set, 2, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smp,
                 nullptr, nullptr};
    writes[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g.set, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                 nullptr, &out, nullptr};
    vkUpdateDescriptorSets(g.dev, 4, writes, 0, nullptr);

    if (!Begin(g)) return -1;
    vkCmdBindPipeline(g.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pso);
    vkCmdBindDescriptorSets(g.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.pll, 0, 1, &g.set, 0, nullptr);
    vkCmdDispatch(g.cmd, 1, 1, 1);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(g.cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0,
                         nullptr);
    if (!Submit(g)) return -1;
    return *static_cast<float*>(g.out.mapped);
}

}  // namespace

int main() {
    Ctx g;
    if (!Init(g)) {
        Check(false, "Vulkan init");
        std::printf("%d checks, %d failed\n", g_checks, g_fails);
        return 1;
    }
    Check(true, "Vulkan init");

    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[0], kInsideUv, kInsideUv, kNearRef), 1.0f,
              "Vulkan GEQUAL in-bounds near is lit");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[0], kInsideUv, kInsideUv, kFarRef), 0.0f,
              "Vulkan GEQUAL in-bounds far is shadowed");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[1], kInsideUv, kInsideUv, kFarRef), 1.0f,
              "Vulkan LEQUAL in-bounds far is lit");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[1], kInsideUv, kInsideUv, kNearRef), 0.0f,
              "Vulkan LEQUAL in-bounds near is shadowed");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[0], kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "Vulkan GEQUAL BORDER reversed Xbox 1 is lit outside");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[1], kOutsideUv, kInsideUv, kNearRef), 1.0f,
              "Vulkan LEQUAL BORDER reversed Xbox 0 is lit outside");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[2], kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "Vulkan GEQUAL BORDER unreversed Xbox 1 is shadowed outside");
    CheckNear(Dispatch(g, g.cmp_pso, g.depth.view, g.cmp_samp[3], kOutsideUv, kInsideUv, kNearRef), 0.0f,
              "Vulkan LEQUAL BORDER unreversed Xbox 0 is shadowed outside");
    CheckNear(Dispatch(g, g.col_pso, g.colour.view, g.col_samp, kOutsideUv, kInsideUv, 0), 1.0f,
              "Vulkan non-shadow BORDER colour keeps Xbox border 1");

    std::printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
