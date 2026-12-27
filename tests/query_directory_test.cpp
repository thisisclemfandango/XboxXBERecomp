// NtQueryDirectoryFile search masks: empty and NULL FileName list every entry.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "cpu/x86_context.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace fs = std::filesystem;

namespace kernel {

uint8_t* g_base = nullptr;

namespace {

KernelFn g_exports[400]{};

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

constexpr uint32_t kStack = 0x80020000;
constexpr uint32_t kScratch = 0x80021000;

uint32_t g_bump = kScratch;

uint32_t Alloc(uint32_t n) {
    uint32_t a = g_bump;
    g_bump += (n + 15u) & ~15u;
    return a;
}

void WriteAnsi(uint32_t str, uint32_t buf, const char* s, uint16_t len) {
    W16(str, len);
    W16(str + 2, len);
    W32(str + 4, buf);
    if (buf && s && len) std::memcpy(HostPtr(buf), s, len);
}

uint32_t MakeAnsi(const char* s) {
    uint16_t len = uint16_t(std::strlen(s));
    uint32_t buf = Alloc(len + 1);
    uint32_t str = Alloc(8);
    WriteAnsi(str, buf, s, len);
    return str;
}

uint32_t MakeEmptyAnsi(bool with_buffer) {
    uint32_t str = Alloc(8);
    uint32_t buf = with_buffer ? Alloc(1) : 0;
    WriteAnsi(str, buf, "", 0);
    return str;
}

uint32_t MakeAttrs(const char* path) {
    uint32_t name = MakeAnsi(path);
    uint32_t attrs = Alloc(12);
    W32(attrs, 0);
    W32(attrs + 4, name);
    W32(attrs + 8, 0x40);  // OBJ_CASE_INSENSITIVE
    return attrs;
}

uint32_t Call(uint32_t ordinal, std::initializer_list<uint32_t> args) {
    X86Context ctx{};
    ctx.esp = kStack;
    W32(ctx.esp, 0);
    int i = 0;
    for (uint32_t a : args) W32(ctx.esp + 4 + 4 * uint32_t(i++), a);
    if (!g_exports[ordinal]) {
        std::printf("FAIL missing export %u\n", ordinal);
        g_fails++;
        return 0xFFFFFFFFu;
    }
    g_exports[ordinal](ctx, g_base);
    return ctx.eax;
}

uint32_t OpenDir(const char* path) {
    uint32_t handle_out = Alloc(4);
    uint32_t iosb = Alloc(8);
    uint32_t attrs = MakeAttrs(path);
    uint32_t st = Call(190, {handle_out, 0x00100001, attrs, iosb, 0, 0, 0, 1, 1});
    if (st != kSuccess) return 0;
    return R32(handle_out);
}

std::string EntryName(uint32_t info) {
    uint32_t n = R32(info + 0x3C);
    return std::string(reinterpret_cast<const char*>(HostPtr(info + 0x40)), n);
}

std::vector<std::string> List(uint32_t dir, uint32_t mask, uint32_t restart, uint32_t* first_status = nullptr) {
    std::vector<std::string> names;
    uint32_t iosb = Alloc(8);
    uint32_t info = Alloc(0x80);
    bool first = true;
    for (;;) {
        uint32_t st = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, first ? mask : 0, first ? restart : 0});
        if (first && first_status) *first_status = st;
        first = false;
        if (st == kNoSuchFile || st == kNoMoreFiles) break;
        if (st != kSuccess) {
            names.push_back("!status");
            break;
        }
        names.push_back(EntryName(info));
        mask = 0;
        restart = 0;
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::string> Continue(uint32_t dir, uint32_t mask) {
    std::vector<std::string> names;
    uint32_t iosb = Alloc(8);
    uint32_t info = Alloc(0x80);
    for (;;) {
        uint32_t st = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, mask, 0});
        if (st == kNoSuchFile || st == kNoMoreFiles) break;
        if (st != kSuccess) {
            names.push_back("!status");
            break;
        }
        names.push_back(EntryName(info));
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool Has(const std::vector<std::string>& names, const char* want) {
    return std::find(names.begin(), names.end(), want) != names.end();
}

bool SameSet(const std::vector<std::string>& names, std::initializer_list<const char*> want) {
    if (names.size() != want.size()) return false;
    for (const char* w : want)
        if (!Has(names, w)) return false;
    return true;
}

void Touch(const fs::path& p) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).put('x');
}

}  // namespace

void RegisterExport(uint32_t ordinal, const char*, KernelFn fn) {
    if (ordinal < 400) g_exports[ordinal] = fn;
}
uint32_t RegisterData(uint32_t, const char*, uint32_t) { return 0; }
uint32_t DataAddress(uint32_t) { return 0; }
const char* ExportName(uint32_t) { return "?"; }
bool HasExport(uint32_t ordinal) { return ordinal < 400 && g_exports[ordinal]; }
const char* OrdinalName(uint32_t) { return "?"; }

Thread* Current() { return nullptr; }
ThreadRef CurrentRef() { return nullptr; }
void QueueApc(Thread&, uint32_t, uint32_t, uint32_t, uint32_t) {}
void StartHostThread(const char*, std::function<void(X86Context&)>) {}
uint32_t CallGuest(X86Context&, uint32_t, const uint32_t*, size_t) { return 0; }
void LogGuestStack(X86Context&, int) {}
void SuspendPoint() {}
bool RunApcs(Thread&) { return false; }

}  // namespace kernel

int main() {
    using namespace kernel;

    if (!mem::Init()) {
        std::printf("FAIL mem::Init\n");
        return 1;
    }
    g_base = mem::Base();

    fs::path root = fs::temp_directory_path() / "xbe_query_directory_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::path game = root / "game";
    fs::path data = root / "data";
    Touch(game / "Shaders" / "ShadersPack.dat");
    Touch(game / "Shaders" / "readme");
    Touch(game / "Shaders" / "notes.txt");
    MountDefaults(game.string(), data.string());

    uint32_t dir = OpenDir("D:\\Shaders");
    Expect(dir != 0, "open D:\\Shaders");
    if (!dir) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }

    const auto kAll = {"ShadersPack.dat", "readme", "notes.txt"};

    uint32_t st = 0;
    auto empty = List(dir, MakeEmptyAnsi(true), 1, &st);
    Expect(st == kSuccess, "empty FileName with a buffer returns success");
    Expect(SameSet(empty, kAll), "empty FileName lists files with and without extensions");

    dir = OpenDir("D:\\Shaders");
    auto empty_null_buf = List(dir, MakeEmptyAnsi(false), 1, &st);
    Expect(st == kSuccess, "empty FileName with a null buffer returns success");
    Expect(SameSet(empty_null_buf, kAll), "empty FileName with a null buffer lists every entry");

    dir = OpenDir("D:\\Shaders");
    auto none = List(dir, 0, 1, &st);
    Expect(st == kSuccess, "NULL FileName returns success");
    Expect(SameSet(none, kAll), "NULL FileName lists every entry");

    dir = OpenDir("D:\\Shaders");
    auto star = List(dir, MakeAnsi("*"), 1, &st);
    Expect(st == kSuccess, "* returns success");
    Expect(SameSet(star, kAll), "* lists every entry");

    dir = OpenDir("D:\\Shaders");
    auto star_dot = List(dir, MakeAnsi("*.*"), 1, &st);
    Expect(st == kSuccess, "*.* returns success");
    Expect(SameSet(star_dot, kAll), "*.* lists files with and without extensions");

    dir = OpenDir("D:\\Shaders");
    auto dat = List(dir, MakeAnsi("*.dat"), 1, &st);
    Expect(st == kSuccess, "*.dat returns success");
    Expect(SameSet(dat, {"ShadersPack.dat"}), "*.dat matches only the .dat file");

    dir = OpenDir("D:\\Shaders");
    auto prefix = List(dir, MakeAnsi("Shader*"), 1, &st);
    Expect(SameSet(prefix, {"ShadersPack.dat"}), "Shader* matches the pack name");

    dir = OpenDir("D:\\Shaders");
    auto qm = List(dir, MakeAnsi("????me"), 1, &st);
    Expect(SameSet(qm, {"readme"}), "? matches a single character");

    dir = OpenDir("D:\\Shaders");
    auto nocase = List(dir, MakeAnsi("shaderspack.dat"), 1, &st);
    Expect(SameSet(nocase, {"ShadersPack.dat"}), "pattern match ignores case");

    dir = OpenDir("D:\\Shaders");
    auto dos_star = List(dir, MakeAnsi("<.dat"), 1, &st);
    Expect(SameSet(dos_star, {"ShadersPack.dat"}), "DOS_STAR <.dat matches the .dat file");

    dir = OpenDir("D:\\Shaders");
    auto dos_qm = List(dir, MakeAnsi(">>>>me"), 1, &st);
    Expect(SameSet(dos_qm, {"readme"}), "DOS_QM >>>>me matches readme");

    dir = OpenDir("D:\\Shaders");
    auto dos_dot = List(dir, MakeAnsi("<\"txt"), 1, &st);
    Expect(SameSet(dos_dot, {"notes.txt"}), "DOS_DOT <\"txt matches notes.txt");

    dir = OpenDir("D:\\Shaders");
    auto translated = List(dir, MakeAnsi("<\"dat"), 1, &st);
    Expect(SameSet(translated, {"ShadersPack.dat"}), "translated *.dat mask <\"dat matches the pack");

    dir = OpenDir("D:\\Shaders");
    uint32_t iosb = Alloc(8);
    uint32_t info = Alloc(0x80);
    uint32_t one = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, MakeAnsi("*.dat"), 1});
    Expect(one == kSuccess, "first *.dat query returns the pack");
    auto rest_null = Continue(dir, 0);
    Expect(rest_null.empty(), "later NULL FileName keeps the *.dat mask");

    dir = OpenDir("D:\\Shaders");
    one = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, MakeAnsi("*.dat"), 1});
    Expect(one == kSuccess, "restart *.dat query returns the pack");
    auto rest_empty = Continue(dir, MakeEmptyAnsi(true));
    Expect(rest_empty.empty(), "later empty FileName keeps the *.dat mask");

    dir = OpenDir("D:\\Shaders");
    one = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, MakeEmptyAnsi(true), 1});
    Expect(one == kSuccess, "first empty query returns one entry");
    std::string first_name = one == kSuccess ? EntryName(info) : std::string();
    auto more_null = Continue(dir, 0);
    Expect(more_null.size() + 1 == 3, "later NULL FileName continues an empty-mask scan");
    Expect(!first_name.empty() && !Has(more_null, first_name.c_str()),
           "later NULL FileName does not repeat the first entry");

    dir = OpenDir("D:\\Shaders");
    one = Call(207, {dir, 0, 0, 0, iosb, info, 0x80, 1, MakeEmptyAnsi(true), 1});
    Expect(one == kSuccess, "second empty query returns one entry");
    first_name = one == kSuccess ? EntryName(info) : std::string();
    auto more_empty = Continue(dir, MakeEmptyAnsi(true));
    Expect(more_empty.size() + 1 == 3, "later empty FileName continues an empty-mask scan");
    Expect(!first_name.empty() && !Has(more_empty, first_name.c_str()),
           "later empty FileName does not repeat the first entry");

    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
