// InsertCallback is a pushbuffer software method, not a write of 0x1D8C alone.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/insert_callback.h"
#include "xdk/push_exec.h"

namespace kernel {
uint8_t* g_base = nullptr;
}

using namespace d3d;
using namespace kernel;

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
    std::fflush(stdout);
}

constexpr uint32_t kStackTop = 0xD0010000;
constexpr uint32_t kCallback = 0x00041000;
constexpr uint32_t kContext = 0xA5A5A5A5;
constexpr uint32_t kDev = 0x80030000;

X86Context g_ctx{};
uint32_t g_seen_fn = 0;
uint32_t g_seen_ctx = 0;
int g_calls = 0;
uint32_t g_entry_esp = 0;
uint32_t g_entry_eax = 0;

void HostCallback(X86Context& ctx, uint8_t*) {
    g_calls++;
    g_seen_fn = kCallback;
    g_seen_ctx = R32(ctx.esp + 4);
    g_entry_esp = ctx.esp;
    g_entry_eax = ctx.eax;
    ctx.eax = 0x11111111;
    ctx.ecx = 0x22222222;
    ctx.edx = 0x33333333;
    ctx.ebx = 0x44444444;
    ctx.esi = 0x55555555;
    ctx.edi = 0x66666666;
    ctx.ebp = 0x77777777;
    ctx.esp -= 16;
}

struct CallbackSink : PushSink {
    std::map<uint32_t, uint32_t> mem;
    InsertCallbackPush push;

    uint32_t Read(uint32_t va) const override {
        auto it = mem.find(va);
        return it == mem.end() ? 0 : it->second;
    }
    void OnMethod(uint32_t method, uint32_t value) override { push.OnMethod(method, value); }
    void OnDraw(const PushDraw&) override {}

    void WriteStream(uint32_t at, const std::vector<uint32_t>& words) {
        for (uint32_t i = 0; i < words.size(); i++) mem[at + i * 4] = words[i];
    }
};

std::vector<uint32_t> InsertStream(uint32_t nop_param, uint32_t routine, uint32_t context) {
    return {
        PushHeader(kPushZStencilClear, 2), routine, context,
        PushHeader(kPushNop, 1), nop_param,
    };
}

void ResetCall() {
    g_calls = 0;
    g_seen_fn = 0;
    g_seen_ctx = 0;
    g_ctx = {};
    g_ctx.esp = kStackTop;
    g_ctx.eax = 0xA0A0A0A0;
    g_ctx.ecx = 0xC0C0C0C0;
    g_ctx.edx = 0xD0D0D0D0;
    g_ctx.ebx = 0xB0B0B0B0;
    g_ctx.esi = 0x51515151;
    g_ctx.edi = 0xD1D1D1D1;
    g_ctx.ebp = 0xB1B1B1B1;
}

void WalkNop(uint32_t nop_param, uint32_t routine, uint32_t context) {
    CallbackSink sink;
    PushExec exec;
    auto words = InsertStream(nop_param, routine, context);
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
}

void ExpectFired(const char* label) {
    Expect(g_calls == 1, label);
    Expect(g_seen_ctx == kContext, "callback receives the 0x1D90 context");
}

void TestLaterReadCallback() {
    ResetCall();
    WalkNop(6, kCallback, kContext);
    ExpectFired("later NO_OPERATION 6 runs the InsertCallback routine");
}

void TestLaterWriteCallback() {
    ResetCall();
    WalkNop(7, kCallback, kContext);
    Expect(g_calls == 1, "later NO_OPERATION 7 runs the InsertCallback routine");
}

void TestEarlyReadCallback() {
    ResetCall();
    WalkNop(0x314, kCallback, kContext);
    Expect(g_calls == 1, "D3D8 3911 NO_OPERATION 0x314 runs the InsertCallback routine");
}

void TestEarlyWriteCallback() {
    ResetCall();
    WalkNop(0x318, kCallback, kContext);
    Expect(g_calls == 1, "D3D8 3911 NO_OPERATION 0x318 runs the InsertCallback routine");
}

void TestMethod1D8CAloneDoesNotFire() {
    ResetCall();
    CallbackSink sink;
    PushExec exec;
    std::vector<uint32_t> words = {PushHeader(kPushZStencilClear, 1), kCallback};
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(g_calls == 0, "writing 0x1D8C alone does not invoke a callback");
}

void TestClearThenFenceNopDoesNotFire() {
    ResetCall();
    CallbackSink sink;
    PushExec exec;
    std::vector<uint32_t> words = {
        PushHeader(kPushZStencilClear, 1), 0x00FFFFFF,
        PushHeader(kPushNop, 1), 0x310,
    };
    sink.WriteStream(kDev, words);
    exec.Run(sink, kDev, kDev + uint32_t(words.size()) * 4);
    Expect(g_calls == 0, "Clear plus the fence NOP does not treat 0x1D8C as a callback");
}

void TestNoiseNopDoesNotFire() {
    ResetCall();
    WalkNop(0x31C, kCallback, kContext);
    Expect(g_calls == 0, "D3D8 3911 noise NOP 0x31C does not run an InsertCallback");
}

void TestNullCallbackDoesNotCrash() {
    ResetCall();
    WalkNop(6, 0, kContext);
    Expect(g_calls == 0, "NULL InsertCallback routine is skipped");
}

void TestRegistersAndStackSurvive() {
    ResetCall();
    uint32_t esp = g_ctx.esp;
    WalkNop(6, kCallback, kContext);
    Expect(g_calls == 1, "register check runs the callback");
    Expect(g_ctx.esp == esp, "InsertCallback leaves ESP unchanged");
    Expect(g_ctx.eax == 0xA0A0A0A0 && g_ctx.ecx == 0xC0C0C0C0 && g_ctx.edx == 0xD0D0D0D0 && g_ctx.ebx == 0xB0B0B0B0 &&
               g_ctx.esi == 0x51515151 && g_ctx.edi == 0xD1D1D1D1 && g_ctx.ebp == 0xB1B1B1B1,
           "InsertCallback restores guest registers");
}

}  // namespace

X86Context& kernel::CurrentContext() { return g_ctx; }

uint32_t kernel::CallGuest(X86Context& ctx, uint32_t fn, const uint32_t* args, size_t count) {
    struct {
        uint32_t eax, ecx, edx, ebx, esi, edi, ebp;
    } saved{ctx.eax, ctx.ecx, ctx.edx, ctx.ebx, ctx.esi, ctx.edi, ctx.ebp};
    uint32_t esp = ctx.esp;
    for (const uint32_t* p = args + count; p != args;) {
        ctx.esp -= 4;
        W32(ctx.esp, *--p);
    }
    ctx.esp -= 4;
    W32(ctx.esp, 0xFFFFFFF0u);
    x86_icall(ctx, g_base, fn);
    uint32_t result = ctx.eax;
    ctx.eax = saved.eax;
    ctx.ecx = saved.ecx;
    ctx.edx = saved.edx;
    ctx.ebx = saved.ebx;
    ctx.esi = saved.esi;
    ctx.edi = saved.edi;
    ctx.ebp = saved.ebp;
    ctx.esp = esp;
    return result;
}

void x86_icall(X86Context& ctx, uint8_t* base, uint32_t target) {
    if (target == kCallback) {
        HostCallback(ctx, base);
        return;
    }
    std::printf("FAIL unexpected guest call %08X\n", target);
    g_fails++;
}

void x86_trap(X86Context&, uint32_t va, const char* what) {
    std::printf("FAIL trap %08X %s\n", va, what);
    g_fails++;
}

int main() {
    if (!mem::Init()) {
        std::printf("FAIL mem::Init\n");
        return 1;
    }
    kernel::g_base = mem::Base();
    if (!mem::Commit(kStackTop - 0x2000, 0x2000) || !mem::Commit(kCallback, 0x1000)) {
        std::printf("FAIL commit guest pages\n");
        return 1;
    }

    TestLaterReadCallback();
    TestLaterWriteCallback();
    TestEarlyReadCallback();
    TestEarlyWriteCallback();
    TestMethod1D8CAloneDoesNotFire();
    TestClearThenFenceNopDoesNotFire();
    TestNoiseNopDoesNotFire();
    TestNullCallbackDoesNotCrash();
    TestRegistersAndStackSurvive();

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
