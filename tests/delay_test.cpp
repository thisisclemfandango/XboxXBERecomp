#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace kernel {

uint8_t* g_base = nullptr;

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

int64_t NowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

constexpr int64_t kHourNs = 3600ll * 1000000000ll;
constexpr int64_t kNearOverflowDue = -(std::numeric_limits<int64_t>::max() / 100 + 1);

ObjectRef UnsignaledEvent() {
    auto ev = std::make_shared<Object>(ObjType::Event);
    ev->notification = true;
    ev->signal = 0;
    return ev;
}

}  // namespace

Thread* Current() { return nullptr; }
ThreadRef CurrentRef() { return nullptr; }
void QueueApc(Thread&, uint32_t, uint32_t, uint32_t, uint32_t) {}
void StartHostThread(const char*, std::function<void(X86Context&)>) {}
uint32_t CallGuest(X86Context&, uint32_t, const uint32_t*, size_t) { return 0; }
void LogGuestStack(X86Context&, int) {}
void SuspendPoint() {}
bool RunApcs(Thread&) { return false; }
void RegisterExport(uint32_t, const char*, KernelFn) {}
uint32_t RegisterData(uint32_t, const char*, uint32_t) { return 0; }
uint32_t DataAddress(uint32_t) { return 0; }
const char* ExportName(uint32_t) { return "?"; }
bool HasExport(uint32_t) { return false; }
const char* OrdinalName(uint32_t) { return "?"; }

}  // namespace kernel

int main(int argc, char** argv) {
    using namespace kernel;
    using clock = std::chrono::steady_clock;

    if (argc > 1 && std::strcmp(argv[1], "--infinite-child") == 0) {
        std::thread sleeper([] { DelayExecution(std::numeric_limits<int64_t>::min(), false); });
        sleeper.detach();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::_Exit(0);
    }

    if (!mem::Init()) {
        std::printf("FAIL mem::Init\n");
        return 1;
    }
    g_base = mem::Base();

    const int64_t inf_due = std::numeric_limits<int64_t>::min();
    int64_t now = NowNs();
    int64_t inf_deadline = ToDeadline(inf_due);
    Expect(inf_deadline - now > kHourNs, "ToDeadline INT64_MIN is more than an hour ahead");

    now = NowNs();
    int64_t near_deadline = ToDeadline(kNearOverflowDue);
    Expect(near_deadline > now, "ToDeadline near-overflow negative relative stays in the future");
    Expect(near_deadline - now > kHourNs, "ToDeadline near-overflow negative relative is more than an hour ahead");

    now = NowNs();
    int64_t zero_deadline = ToDeadline(0);
    Expect(zero_deadline <= NowNs() + 1000000, "ToDeadline absolute zero is already due");

    now = NowNs();
    int64_t rel_deadline = ToDeadline(-100000);
    int64_t rel_delta = rel_deadline - now;
    Expect(rel_delta >= 9000000 && rel_delta <= 20000000, "ToDeadline 10 ms relative lands about 10 ms ahead");

    now = NowNs();
    int64_t abs_deadline = ToDeadline(Now100ns() + 100000);
    int64_t abs_delta = abs_deadline - now;
    Expect(abs_delta >= 9000000 && abs_delta <= 20000000, "ToDeadline 10 ms absolute lands about 10 ms ahead");

    now = NowNs();
    int64_t past_deadline = ToDeadline(1);
    Expect(past_deadline <= NowNs() + 1000000, "ToDeadline absolute past is already due");

    {
        ObjectRef ev = UnsignaledEvent();
        std::atomic<bool> done{false};
        std::thread waiter([&] {
            Wait({ev}, false, inf_due, false);
            done = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        Expect(!done.load(), "Wait INT64_MIN stays blocked on an unsignaled event");
        SetEvent(*ev);
        waiter.join();
        Expect(done.load(), "Wait INT64_MIN returns after the event is set");
    }

    {
        auto t0 = clock::now();
        uint32_t st = DelayExecution(0, false);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count();
        Expect(st == kSuccess, "DelayExecution zero returns success");
        Expect(ms < 50, "DelayExecution zero returns immediately");
    }

    {
        auto t0 = clock::now();
        uint32_t st = DelayExecution(-100000, false);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count();
        Expect(st == kSuccess, "DelayExecution 10 ms relative returns success");
        Expect(ms >= 8 && ms < 200, "DelayExecution 10 ms relative waits about 10 ms");
    }

    {
        auto t0 = clock::now();
        uint32_t st = DelayExecution(Now100ns() + 100000, false);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count();
        Expect(st == kSuccess, "DelayExecution 10 ms absolute returns success");
        Expect(ms >= 8 && ms < 200, "DelayExecution 10 ms absolute waits about 10 ms");
    }

    {
        std::atomic<bool> done{false};
        std::thread sleeper([&] {
            DelayExecution(inf_due, false);
            done = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        Expect(!done.load(), "KeDelayExecutionThread INT64_MIN stays asleep");
        sleeper.detach();
    }

    {
        std::atomic<bool> done{false};
        std::thread sleeper([&] {
            DelayExecution(kNearOverflowDue, false);
            done = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        Expect(!done.load(), "KeDelayExecutionThread near-overflow negative relative stays asleep");
        sleeper.detach();
    }

    {
        char exe[MAX_PATH];
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        std::string cmd = std::string("\"") + exe + "\" --infinite-child";
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        BOOL started = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
        Expect(started, "infinite sleep child starts");
        if (started) {
            DWORD wait = WaitForSingleObject(pi.hProcess, 2000);
            Expect(wait == WAIT_OBJECT_0, "infinite sleep child exits on process shutdown");
            if (wait != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
