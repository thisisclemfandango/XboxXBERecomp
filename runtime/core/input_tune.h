#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "core/input.h"

namespace input {

constexpr uint32_t kDeadzoneMax = 40;
constexpr uint32_t kDeadzoneDefault = 0;

int16_t InvertAxis(int16_t v);  // INT16_MIN -> INT16_MAX, no signed overflow
void ApplyRadialDeadzone(int16_t& x, int16_t& y, uint32_t percent);
void ApplyRumbleGate(bool rumble_enabled, uint16_t& left, uint16_t& right);

enum class Action : uint8_t {
    A,
    B,
    X,
    Y,
    Black,
    White,
    Start,
    Back,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    LeftThumb,
    RightThumb,
    LeftTrigger,
    RightTrigger,
    LeftStickLeft,
    LeftStickRight,
    LeftStickUp,
    LeftStickDown,
    RightStickLeft,
    RightStickRight,
    RightStickUp,
    RightStickDown,
    Count
};

enum class PadButton : uint8_t {
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    Start,
    Back,
    LeftThumb,
    RightThumb,
    A,
    B,
    X,
    Y,
    LeftShoulder,
    RightShoulder,
    LeftTrigger,
    RightTrigger,
    None = 0xFF
};

struct Bindings {
    uint16_t key[size_t(Action::Count)];      // Win32 VK codes, 0 = unbound
    PadButton button[size_t(Action::Count)];  // None = unbound
    Bindings();                               // fills DefaultBindings()
};

Bindings DefaultBindings();
const char* ActionLabel(Action a);  // overlay labels, e.g. "A", "LEFT STICK UP"
const char* ActionKey(Action a);    // toml keys, e.g. "a", "left_stick_up"
bool StickAction(Action a);
const char* KeyLabel(uint16_t vk);  // "SPACE", "W", "NONE"
const char* ButtonLabel(PadButton b);  // "A", "LB", "NONE"
bool ParseKeyName(std::string_view name, uint16_t& vk);
bool ParseButtonName(std::string_view name, PadButton& button);
const char* KeyName(uint16_t vk);      // toml value, lowercase, e.g. "space"
const char* ButtonName(PadButton b);   // toml value, e.g. "a", "lb"

void ApplyControllerBindings(const Pad& physical, Pad& out, const Bindings& bindings);

// Merge keyboard into pad. key_down(vk) is true when that VK is held.
// Digital actions OR onto buttons/analog. Stick actions write axes to +/-32767 when held,
// and keep the larger magnitude if the controller already moved that axis.
void ApplyKeyboardBindings(Pad& pad, const Bindings& bindings, bool (*key_down)(uint16_t vk));

// Deadzone on both sticks, then invert_x / invert_y on the right stick only.
void ApplyStickSettings(Pad& pad, uint32_t stick_deadzone, bool invert_x, bool invert_y);

}  // namespace input
