#pragma once
// Controller input as named buttons, like the PC version's controllerManager:
// a set of held buttons plus the ones that went down this frame.
#include <cstdint>
#include <initializer_list>
#include <string>

enum Button {
    BTN_CROSS = 0, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE,
    BTN_OPTIONS, BTN_TOUCHPAD,
    BTN_L1, BTN_R1, BTN_L2, BTN_R2, BTN_L3, BTN_R3,
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT,
    BTN_STICK_UP, BTN_STICK_DOWN, BTN_STICK_LEFT, BTN_STICK_RIGHT,
    BTN_COUNT
};

// Name shown in the hotkey menu and stored in controls.json ("Cross", "Left", ...)
const char* buttonName(int b);
int buttonFromName(const std::string& name);  // -1 if unknown

struct InputState {
    uint32_t held = 0;
    uint32_t pressed = 0;
    bool quit = false;

    bool isHeld(int b) const { return (held >> b) & 1u; }
    bool wasPressed(int b) const { return (pressed >> b) & 1u; }
    bool anyHeld(std::initializer_list<int> bs) const {
        for (int b : bs) if (isHeld(b)) return true;
        return false;
    }
    bool anyPressed(std::initializer_list<int> bs) const {
        for (int b : bs) if (wasPressed(b)) return true;
        return false;
    }
};

bool inputInit();
void inputPause(bool paused);  // stop reading the controller (system keyboard open)
void inputInject(uint32_t held);  // desktop test scripts: extra buttons held this frame
InputState inputPoll();
int inputUserId();  // PS4 user who owns the controller (for the on-screen keyboard)
