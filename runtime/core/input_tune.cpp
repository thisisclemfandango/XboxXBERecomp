#include "core/input_tune.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace input {

namespace {

constexpr size_t kActions = size_t(Action::Count);

struct ActionInfo {
    const char* label;
    const char* key;
    uint16_t vk;
    PadButton button;
};

constexpr uint16_t kVkTab = 0x09;
constexpr uint16_t kVkReturn = 0x0D;
constexpr uint16_t kVkShift = 0x10;
constexpr uint16_t kVkSpace = 0x20;
constexpr uint16_t kVkLeft = 0x25;
constexpr uint16_t kVkUp = 0x26;
constexpr uint16_t kVkRight = 0x27;
constexpr uint16_t kVkDown = 0x28;

constexpr ActionInfo kActionInfo[kActions] = {
    {"A", "a", kVkSpace, PadButton::A},
    {"B", "b", kVkShift, PadButton::B},
    {"X", "x", 'E', PadButton::X},
    {"Y", "y", 'Q', PadButton::Y},
    {"BLACK", "black", 'R', PadButton::RightShoulder},
    {"WHITE", "white", 'T', PadButton::LeftShoulder},
    {"START", "start", kVkReturn, PadButton::Start},
    {"BACK", "back", kVkTab, PadButton::Back},
    {"DPAD UP", "dpad_up", kVkUp, PadButton::DpadUp},
    {"DPAD DOWN", "dpad_down", kVkDown, PadButton::DpadDown},
    {"DPAD LEFT", "dpad_left", kVkLeft, PadButton::DpadLeft},
    {"DPAD RIGHT", "dpad_right", kVkRight, PadButton::DpadRight},
    {"LEFT THUMB", "left_thumb", 'F', PadButton::LeftThumb},
    {"RIGHT THUMB", "right_thumb", 'G', PadButton::RightThumb},
    {"LEFT TRIGGER", "left_trigger", 'Z', PadButton::LeftTrigger},
    {"RIGHT TRIGGER", "right_trigger", 'C', PadButton::RightTrigger},
    {"LEFT STICK LEFT", "left_stick_left", 'A', PadButton::None},
    {"LEFT STICK RIGHT", "left_stick_right", 'D', PadButton::None},
    {"LEFT STICK UP", "left_stick_up", 'W', PadButton::None},
    {"LEFT STICK DOWN", "left_stick_down", 'S', PadButton::None},
    {"RIGHT STICK LEFT", "right_stick_left", 'J', PadButton::None},
    {"RIGHT STICK RIGHT", "right_stick_right", 'L', PadButton::None},
    {"RIGHT STICK UP", "right_stick_up", 'I', PadButton::None},
    {"RIGHT STICK DOWN", "right_stick_down", 'K', PadButton::None},
};

constexpr int kAnalogA = 0;
constexpr int kAnalogB = 1;
constexpr int kAnalogX = 2;
constexpr int kAnalogY = 3;
constexpr int kAnalogBlack = 4;  // Poll fills this from the right shoulder
constexpr int kAnalogWhite = 5;  // Poll fills this from the left shoulder
constexpr int kAnalogLeftTrigger = 6;
constexpr int kAnalogRightTrigger = 7;

struct KeyInfo {
    uint16_t vk;
    const char* name;
    const char* label;
};

constexpr KeyInfo kKeys[] = {
    {0x08, "backspace", "BACKSPACE"}, {0x09, "tab", "TAB"},         {0x0D, "return", "RETURN"},
    {0x10, "shift", "SHIFT"},         {0x11, "control", "CONTROL"}, {0x12, "alt", "ALT"},
    {0x1B, "escape", "ESCAPE"},       {0x20, "space", "SPACE"},     {0x21, "prior", "PAGE UP"},
    {0x22, "next", "PAGE DOWN"},      {0x23, "end", "END"},         {0x24, "home", "HOME"},
    {0x25, "left", "LEFT"},           {0x26, "up", "UP"},           {0x27, "right", "RIGHT"},
    {0x28, "down", "DOWN"},           {0x2D, "insert", "INSERT"},   {0x2E, "delete", "DELETE"},
    {0xA0, "lshift", "LEFT SHIFT"},   {0xA1, "rshift", "RIGHT SHIFT"},
    {0xA2, "lcontrol", "LEFT CONTROL"}, {0xA3, "rcontrol", "RIGHT CONTROL"},
    {0xA4, "lalt", "LEFT ALT"},       {0xA5, "ralt", "RIGHT ALT"},
    {0xBA, "oem_1", ";"},             {0xBB, "oem_plus", "="},      {0xBC, "oem_comma", ","},
    {0xBD, "oem_minus", "-"},         {0xBE, "oem_period", "."},    {0xBF, "oem_2", "/"},
    {0xC0, "oem_3", "`"},             {0xDB, "oem_4", "["},         {0xDC, "oem_5", "\\"},
    {0xDD, "oem_6", "]"},             {0xDE, "oem_7", "'"},
};

struct ButtonInfo {
    PadButton button;
    const char* name;
    const char* label;
};

constexpr ButtonInfo kButtons[] = {
    {PadButton::DpadUp, "dpad_up", "DPAD UP"},
    {PadButton::DpadDown, "dpad_down", "DPAD DOWN"},
    {PadButton::DpadLeft, "dpad_left", "DPAD LEFT"},
    {PadButton::DpadRight, "dpad_right", "DPAD RIGHT"},
    {PadButton::Start, "start", "START"},
    {PadButton::Back, "back", "BACK"},
    {PadButton::LeftThumb, "left_thumb", "LS"},
    {PadButton::RightThumb, "right_thumb", "RS"},
    {PadButton::A, "a", "A"},
    {PadButton::B, "b", "B"},
    {PadButton::X, "x", "X"},
    {PadButton::Y, "y", "Y"},
    {PadButton::LeftShoulder, "lb", "LB"},
    {PadButton::RightShoulder, "rb", "RB"},
    {PadButton::LeftTrigger, "lt", "LT"},
    {PadButton::RightTrigger, "rt", "RT"},
    {PadButton::None, "none", "NONE"},
};

bool Valid(Action a) { return size_t(a) < kActions; }

char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

bool SameName(std::string_view name, const char* text) {
    if (!text || name.size() != std::strlen(text)) return false;
    for (size_t i = 0; i < name.size(); i++) {
        if (Lower(name[i]) != Lower(text[i])) return false;
    }
    return true;
}

const KeyInfo* FindKey(uint16_t vk) {
    for (const KeyInfo& k : kKeys)
        if (k.vk == vk) return &k;
    return nullptr;
}

const ButtonInfo* FindButton(PadButton button) {
    for (const ButtonInfo& b : kButtons)
        if (b.button == button) return &b;
    return nullptr;
}

int AxisMag(int16_t v) { return v == INT16_MIN ? 32768 : std::abs(int(v)); }

int16_t ClampAxis(double v) {
    if (v > 32767.0) return 32767;
    if (v < -32768.0) return INT16_MIN;
    return int16_t(std::lrint(v));
}

void KeepLarger(int16_t& axis, int16_t want) {
    if (AxisMag(want) > AxisMag(axis)) axis = want;
}

uint8_t PhysicalAnalog(const Pad& pad, PadButton button) {
    switch (button) {
        case PadButton::DpadUp: return (pad.buttons & 0x0001) ? 0xFF : 0;
        case PadButton::DpadDown: return (pad.buttons & 0x0002) ? 0xFF : 0;
        case PadButton::DpadLeft: return (pad.buttons & 0x0004) ? 0xFF : 0;
        case PadButton::DpadRight: return (pad.buttons & 0x0008) ? 0xFF : 0;
        case PadButton::Start: return (pad.buttons & 0x0010) ? 0xFF : 0;
        case PadButton::Back: return (pad.buttons & 0x0020) ? 0xFF : 0;
        case PadButton::LeftThumb: return (pad.buttons & 0x0040) ? 0xFF : 0;
        case PadButton::RightThumb: return (pad.buttons & 0x0080) ? 0xFF : 0;
        case PadButton::A: return pad.analog[kAnalogA];
        case PadButton::B: return pad.analog[kAnalogB];
        case PadButton::X: return pad.analog[kAnalogX];
        case PadButton::Y: return pad.analog[kAnalogY];
        case PadButton::RightShoulder: return pad.analog[kAnalogBlack];
        case PadButton::LeftShoulder: return pad.analog[kAnalogWhite];
        case PadButton::LeftTrigger: return pad.analog[kAnalogLeftTrigger];
        case PadButton::RightTrigger: return pad.analog[kAnalogRightTrigger];
        default: return 0;
    }
}

void ApplyAction(Pad& pad, Action action, uint8_t analog) {
    if (!analog) return;
    switch (action) {
        case Action::A: pad.analog[kAnalogA] = std::max(pad.analog[kAnalogA], analog); break;
        case Action::B: pad.analog[kAnalogB] = std::max(pad.analog[kAnalogB], analog); break;
        case Action::X: pad.analog[kAnalogX] = std::max(pad.analog[kAnalogX], analog); break;
        case Action::Y: pad.analog[kAnalogY] = std::max(pad.analog[kAnalogY], analog); break;
        case Action::Black: pad.analog[kAnalogBlack] = std::max(pad.analog[kAnalogBlack], analog); break;
        case Action::White: pad.analog[kAnalogWhite] = std::max(pad.analog[kAnalogWhite], analog); break;
        case Action::LeftTrigger: pad.analog[kAnalogLeftTrigger] = std::max(pad.analog[kAnalogLeftTrigger], analog); break;
        case Action::RightTrigger:
            pad.analog[kAnalogRightTrigger] = std::max(pad.analog[kAnalogRightTrigger], analog);
            break;
        case Action::Start: pad.buttons |= 0x0010; break;
        case Action::Back: pad.buttons |= 0x0020; break;
        case Action::DpadUp: pad.buttons |= 0x0001; break;
        case Action::DpadDown: pad.buttons |= 0x0002; break;
        case Action::DpadLeft: pad.buttons |= 0x0004; break;
        case Action::DpadRight: pad.buttons |= 0x0008; break;
        case Action::LeftThumb: pad.buttons |= 0x0040; break;
        case Action::RightThumb: pad.buttons |= 0x0080; break;
        case Action::LeftStickLeft: KeepLarger(pad.lx, int16_t(-32767)); break;
        case Action::LeftStickRight: KeepLarger(pad.lx, int16_t(32767)); break;
        case Action::LeftStickUp: KeepLarger(pad.ly, int16_t(32767)); break;
        case Action::LeftStickDown: KeepLarger(pad.ly, int16_t(-32767)); break;
        case Action::RightStickLeft: KeepLarger(pad.rx, int16_t(-32767)); break;
        case Action::RightStickRight: KeepLarger(pad.rx, int16_t(32767)); break;
        case Action::RightStickUp: KeepLarger(pad.ry, int16_t(32767)); break;
        case Action::RightStickDown: KeepLarger(pad.ry, int16_t(-32767)); break;
        default: break;
    }
}

}  // namespace

int16_t InvertAxis(int16_t v) {
    if (v == INT16_MIN) return INT16_MAX;
    return int16_t(-v);
}

void ApplyRadialDeadzone(int16_t& x, int16_t& y, uint32_t percent) {
    if (percent == 0) return;
    if (percent > kDeadzoneMax) percent = kDeadzoneMax;
    const double mag = std::sqrt(double(x) * double(x) + double(y) * double(y));
    const double dead = 32767.0 * double(percent) / 100.0;
    if (mag <= dead) {
        x = 0;
        y = 0;
        return;
    }
    constexpr double kFull = 32767.0;
    double scaled = (mag - dead) / (kFull - dead) * kFull;
    if (scaled > kFull) scaled = kFull;
    const double s = scaled / mag;
    x = ClampAxis(double(x) * s);
    y = ClampAxis(double(y) * s);
}

void ApplyRumbleGate(bool rumble_enabled, uint16_t& left, uint16_t& right) {
    if (rumble_enabled) return;
    left = 0;
    right = 0;
}

Bindings::Bindings() {
    for (size_t i = 0; i < kActions; i++) {
        key[i] = kActionInfo[i].vk;
        button[i] = kActionInfo[i].button;
    }
}

Bindings DefaultBindings() { return Bindings(); }

const char* ActionLabel(Action a) { return Valid(a) ? kActionInfo[size_t(a)].label : ""; }

const char* ActionKey(Action a) { return Valid(a) ? kActionInfo[size_t(a)].key : ""; }

const char* KeyLabel(uint16_t vk) {
    if (vk == 0) return "NONE";
    if (vk >= '0' && vk <= '9') {
        thread_local char digit[2];
        digit[0] = char(vk);
        digit[1] = 0;
        return digit;
    }
    if (vk >= 'A' && vk <= 'Z') {
        thread_local char letter[2];
        letter[0] = char(vk);
        letter[1] = 0;
        return letter;
    }
    if (vk >= 0x70 && vk <= 0x7B) {
        thread_local char fn[4];
        std::snprintf(fn, sizeof(fn), "F%u", unsigned(vk - 0x70 + 1));
        return fn;
    }
    if (const KeyInfo* k = FindKey(vk)) return k->label;
    thread_local char other[12];
    std::snprintf(other, sizeof(other), "KEY %u", unsigned(vk));
    return other;
}

const char* ButtonLabel(PadButton b) {
    if (const ButtonInfo* info = FindButton(b)) return info->label;
    return "NONE";
}

bool ParseKeyName(std::string_view name, uint16_t& vk) {
    if (name.empty()) return false;
    if (SameName(name, "none")) {
        vk = 0;
        return true;
    }
    if (name.size() == 1) {
        char c = Lower(name[0]);
        if (c >= 'a' && c <= 'z') {
            vk = uint16_t(c - 'a' + 'A');
            return true;
        }
        if (c >= '0' && c <= '9') {
            vk = uint16_t(c);
            return true;
        }
    }
    if (name.size() >= 2 && Lower(name[0]) == 'f') {
        unsigned n = 0;
        bool digits = true;
        for (size_t i = 1; i < name.size(); i++) {
            if (name[i] < '0' || name[i] > '9') {
                digits = false;
                break;
            }
            n = n * 10 + unsigned(name[i] - '0');
        }
        if (digits && n >= 1 && n <= 12) {
            vk = uint16_t(0x70 + n - 1);
            return true;
        }
    }
    for (const KeyInfo& k : kKeys) {
        if (SameName(name, k.name)) {
            vk = k.vk;
            return true;
        }
    }
    if (name.size() > 3 && Lower(name[0]) == 'v' && Lower(name[1]) == 'k' && name[2] == '_') {
        unsigned n = 0;
        for (size_t i = 3; i < name.size(); i++) {
            if (name[i] < '0' || name[i] > '9') return false;
            n = n * 10 + unsigned(name[i] - '0');
            if (n > 255) return false;
        }
        vk = uint16_t(n);
        return true;
    }
    return false;
}

bool ParseButtonName(std::string_view name, PadButton& button) {
    for (const ButtonInfo& b : kButtons) {
        if (SameName(name, b.name)) {
            button = b.button;
            return true;
        }
    }
    return false;
}

const char* KeyName(uint16_t vk) {
    if (vk == 0) return "none";
    if (vk >= '0' && vk <= '9') {
        thread_local char digit[2];
        digit[0] = char(vk);
        digit[1] = 0;
        return digit;
    }
    if (vk >= 'A' && vk <= 'Z') {
        thread_local char letter[2];
        letter[0] = char(vk - 'A' + 'a');
        letter[1] = 0;
        return letter;
    }
    if (vk >= 0x70 && vk <= 0x7B) {
        thread_local char fn[4];
        std::snprintf(fn, sizeof(fn), "f%u", unsigned(vk - 0x70 + 1));
        return fn;
    }
    if (const KeyInfo* k = FindKey(vk)) return k->name;
    thread_local char other[12];
    std::snprintf(other, sizeof(other), "vk_%u", unsigned(vk));
    return other;
}

const char* ButtonName(PadButton b) {
    if (const ButtonInfo* info = FindButton(b)) return info->name;
    return "none";
}

bool StickAction(Action a) { return a >= Action::LeftStickLeft && a < Action::Count; }

void ApplyControllerBindings(const Pad& physical, Pad& out, const Bindings& bindings) {
    out = physical;
    out.buttons = 0;
    for (uint8_t& v : out.analog) v = 0;
    for (size_t i = 0; i < kActions; i++) {
        PadButton button = bindings.button[i];
        if (button == PadButton::None) continue;
        ApplyAction(out, Action(i), PhysicalAnalog(physical, button));
    }
}

void ApplyKeyboardBindings(Pad& pad, const Bindings& bindings, bool (*key_down)(uint16_t vk)) {
    if (!key_down) return;
    for (size_t i = 0; i < kActions; i++) {
        uint16_t vk = bindings.key[i];
        if (!vk || !key_down(vk)) continue;
        ApplyAction(pad, Action(i), 0xFF);
    }
}

void ApplyStickSettings(Pad& pad, uint32_t stick_deadzone, bool invert_x, bool invert_y) {
    if (stick_deadzone > kDeadzoneMax) stick_deadzone = kDeadzoneMax;
    ApplyRadialDeadzone(pad.lx, pad.ly, stick_deadzone);
    ApplyRadialDeadzone(pad.rx, pad.ry, stick_deadzone);
    if (invert_x) pad.rx = InvertAxis(pad.rx);
    if (invert_y) pad.ry = InvertAxis(pad.ry);
}

}  // namespace input
