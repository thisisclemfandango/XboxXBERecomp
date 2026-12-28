#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "app/app.h"
#include "audio/audio.h"
#include "core/input.h"
#include "core/input_tune.h"
#include "core/log.h"
#include "gpu/backend.h"

namespace {

int g_fails = 0;
std::filesystem::path g_exe_dir;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

int Mag(int16_t v) { return v == INT16_MIN ? 32768 : std::abs(int(v)); }

bool NearFull(int16_t v) { return Mag(v) >= 32760; }

void TestDeadzone() {
    int16_t x = 1000, y = -400;
    input::ApplyRadialDeadzone(x, y, 0);
    Expect(x == 1000 && y == -400, "percent 0 leaves axes unchanged");

    x = 0;
    y = 0;
    input::ApplyRadialDeadzone(x, y, 0);
    Expect(x == 0 && y == 0, "percent 0 leaves a centred stick centred");

    x = 1000;
    y = 0;
    input::ApplyRadialDeadzone(x, y, 20);
    Expect(x == 0 && y == 0, "values inside the deadzone become 0");

    const int dead = int(32767.0 * 20.0 / 100.0);
    x = int16_t(dead);
    y = 0;
    input::ApplyRadialDeadzone(x, y, 20);
    Expect(x == 0 && y == 0, "the deadzone edge itself stays 0");

    x = int16_t(dead + 80);
    y = 0;
    input::ApplyRadialDeadzone(x, y, 20);
    Expect(x > 0 && x < 400, "just outside the deadzone starts near 0");

    int16_t a = 10000, b = 0;
    input::ApplyRadialDeadzone(a, b, 20);
    int16_t c = 20000, d = 0;
    input::ApplyRadialDeadzone(c, d, 20);
    Expect(a > 0 && c > a && c < 32767, "values outside rescale smoothly toward full range");

    x = 32767;
    y = 0;
    input::ApplyRadialDeadzone(x, y, 20);
    Expect(NearFull(x) && y == 0, "full deflection stays at or near full scale");

    x = INT16_MIN;
    y = INT16_MIN;
    input::ApplyRadialDeadzone(x, y, 10);
    Expect(x < 0 && y < 0, "INT16_MIN corners stay in range without overflow");
    Expect(Mag(x) <= 32768 && Mag(y) <= 32768, "corner outputs stay inside int16");

    x = 20000;
    y = 0;
    input::ApplyRadialDeadzone(x, y, 50);
    int16_t cx = 20000, cy = 0;
    input::ApplyRadialDeadzone(cx, cy, 40);
    Expect(x == cx && y == cy, "percent is clamped at 40");
}

void TestInvert() {
    Expect(input::InvertAxis(INT16_MIN) == INT16_MAX, "InvertAxis(INT16_MIN) is INT16_MAX");
    Expect(input::InvertAxis(100) == -100, "InvertAxis flips a normal axis");

    input::Pad pad;
    pad.lx = 1200;
    pad.ly = -800;
    pad.rx = 1500;
    pad.ry = -900;
    input::ApplyStickSettings(pad, 0, true, true);
    Expect(pad.lx == 1200 && pad.ly == -800, "left stick is not inverted");
    Expect(pad.rx == -1500 && pad.ry == 900, "invert_x and invert_y flip right-stick axes only");

    pad.rx = INT16_MIN;
    pad.ry = INT16_MIN;
    input::ApplyStickSettings(pad, 0, true, true);
    Expect(pad.rx == INT16_MAX && pad.ry == INT16_MAX, "invert of INT16_MIN stays in range");
}

void TestRumbleGate() {
    uint16_t left = 1000, right = 2000;
    input::ApplyRumbleGate(false, left, right);
    Expect(left == 0 && right == 0, "rumble_enabled false zeros left and right");
    left = 1000;
    right = 2000;
    input::ApplyRumbleGate(true, left, right);
    Expect(left == 1000 && right == 2000, "rumble_enabled true passes values through unchanged");
}

void TestBindingsIdentity() {
    input::Pad physical;
    physical.connected = true;
    physical.buttons = 0x0011;
    physical.analog[0] = 0xFF;
    physical.analog[4] = 0xFF;
    physical.analog[6] = 80;
    physical.lx = 1234;
    physical.ry = -2222;
    input::Pad out;
    input::ApplyControllerBindings(physical, out, input::DefaultBindings());
    Expect(out.connected && out.buttons == physical.buttons, "identity controller binds keep digital buttons");
    Expect(out.analog[0] == 0xFF && out.analog[4] == 0xFF && out.analog[6] == 80,
           "identity controller binds keep analog buttons and triggers");
    Expect(out.lx == 1234 && out.ry == -2222, "identity controller binds keep sticks");

    input::Bindings rebound = input::DefaultBindings();
    rebound.button[size_t(input::Action::A)] = input::PadButton::B;
    rebound.button[size_t(input::Action::B)] = input::PadButton::A;
    rebound.button[size_t(input::Action::Start)] = input::PadButton::None;
    rebound.button[size_t(input::Action::Back)] = input::PadButton::Start;
    input::Pad swapped;
    swapped.connected = true;
    swapped.analog[0] = 0xFF;
    swapped.analog[1] = 0x80;
    swapped.buttons = 0x0010;
    input::Pad remapped;
    input::ApplyControllerBindings(swapped, remapped, rebound);
    Expect(remapped.analog[0] == 0x80 && remapped.analog[1] == 0xFF, "controller remap swaps A and B");
    Expect((remapped.buttons & 0x0020) != 0 && (remapped.buttons & 0x0010) == 0,
           "controller remap can send Start to Back");
}

bool SameBindings(const input::Bindings& a, const input::Bindings& b) {
    for (size_t i = 0; i < size_t(input::Action::Count); i++) {
        if (a.key[i] != b.key[i] || a.button[i] != b.button[i]) return false;
    }
    return true;
}

void TestSettingsRoundTrip() {
    app::Get() = app::Settings{};
    Expect(app::Get().stick_deadzone == 0, "fresh stick_deadzone is 0");
    Expect(app::Get().rumble_enabled, "fresh rumble_enabled is true");
    Expect(SameBindings(app::Get().bindings, input::DefaultBindings()), "fresh bindings are DefaultBindings");

    std::filesystem::remove(g_exe_dir / "settings.toml");
    app::Load();
    Expect(app::Get().stick_deadzone == 0 && !app::Get().invert_x && app::Get().rumble_enabled,
           "missing settings.toml keeps input defaults");

    app::Get().stick_deadzone = 15;
    app::Get().invert_x = true;
    app::Get().invert_y = true;
    app::Get().rumble_enabled = false;
    app::Get().bindings.key[size_t(input::Action::A)] = 'P';
    app::Get().bindings.button[size_t(input::Action::A)] = input::PadButton::B;
    app::Save();

    app::Get() = app::Settings{};
    app::Load();
    Expect(app::Get().stick_deadzone == 15, "stick_deadzone round-trips through settings.toml");
    Expect(app::Get().invert_x && app::Get().invert_y, "invert flags round-trip through settings.toml");
    Expect(!app::Get().rumble_enabled, "rumble_enabled round-trips through settings.toml");
    Expect(app::Get().bindings.key[size_t(input::Action::A)] == 'P', "custom keyboard bind survives save/load");
    Expect(app::Get().bindings.button[size_t(input::Action::A)] == input::PadButton::B,
           "custom controller bind survives save/load");

    {
        std::ofstream out(g_exe_dir / "settings.toml");
        out << "msaa = 4\n";
    }
    app::Get().stick_deadzone = 11;
    app::Get().invert_x = true;
    app::Get().bindings.key[size_t(input::Action::A)] = 'P';
    app::Load();
    Expect(app::Get().stick_deadzone == 11, "missing stick_deadzone keeps the current value");
    Expect(app::Get().invert_x, "missing invert_x keeps the current value");
    Expect(app::Get().bindings.key[size_t(input::Action::A)] == 'P', "missing bind tables keep current binds");

    {
        std::ofstream out(g_exe_dir / "settings.toml");
        out << "stick_deadzone = 99\n[keyboard_bindings]\na = \"not_a_key\"\n";
    }
    app::Get().bindings.key[size_t(input::Action::A)] = 'P';
    app::Load();
    Expect(app::Get().stick_deadzone == input::kDeadzoneMax, "stick_deadzone clamps to kDeadzoneMax");
    Expect(app::Get().bindings.key[size_t(input::Action::A)] == 'P', "unknown bind names keep that action's current value");
}

}  // namespace

const app::GameInfo app::kGame = {
    .title = L"input_settings_test",
    .short_title = L"input_settings_test",
    .name = L"input_settings_test",
    .log = "input_settings_test",
    .settings = "settings.toml",
    .splash = L"",
    .missing = L"",
};

namespace app {

std::filesystem::path ExeDir() { return g_exe_dir; }
int Instance() { return 0; }
void* Window() { return nullptr; }

}  // namespace app

namespace logx {

void Write(Level, const char*, ...) {}

}  // namespace logx

namespace audio {

void SetOutputMode(uint32_t) {}

}  // namespace audio

namespace gpu {

bool D3D12Supported() { return false; }
bool VulkanSupported() { return false; }

}  // namespace gpu

int main() {
    g_exe_dir = std::filesystem::temp_directory_path() / "xbe_input_settings_test";
    std::error_code ec;
    std::filesystem::remove_all(g_exe_dir, ec);
    std::filesystem::create_directories(g_exe_dir, ec);
    Expect(!ec && std::filesystem::is_directory(g_exe_dir), "temp ExeDir is ready");

    TestDeadzone();
    TestInvert();
    TestRumbleGate();
    TestBindingsIdentity();
    TestSettingsRoundTrip();

    std::filesystem::remove_all(g_exe_dir, ec);
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
