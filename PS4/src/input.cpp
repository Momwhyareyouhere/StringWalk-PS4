#include "input.h"

#include <SDL2/SDL.h>

#include <cstring>

#include "platform.h"

#ifdef SW_PS4
#include <orbis/Pad.h>
#include <orbis/UserService.h>
static int padHandle = -1;
#endif
static int userId = 0xFF;  // ORBIS_USER_SERVICE_USER_ID_SYSTEM

static const char* NAMES[BTN_COUNT] = {
    "Cross", "Circle", "Square", "Triangle",
    "Options", "Touchpad",
    "L1", "R1", "L2", "R2", "L3", "R3",
    "Up", "Down", "Left", "Right",
    "Stick Up", "Stick Down", "Stick Left", "Stick Right",
};

const char* buttonName(int b) { return (b >= 0 && b < BTN_COUNT) ? NAMES[b] : "?"; }

int buttonFromName(const std::string& name)
{
    for (int i = 0; i < BTN_COUNT; i++)
        if (name == NAMES[i]) return i;
    return -1;
}

int inputUserId() { return userId; }

// Sticks and triggers count as pressed past half-way and released below 35%
// (the hysteresis of the PC version, so a resting stick doesn't flicker).
static const float PRESS_THRESHOLD = 0.5f;
static const float RELEASE_THRESHOLD = 0.35f;

static uint32_t prevHeld = 0;
static uint32_t injected = 0;
static bool padPaused = false;

void inputPause(bool paused) { padPaused = paused; }

void inputInject(uint32_t h) { injected = h; }

static void analogButton(uint32_t& held, int button, float amount)
{
    bool was = (prevHeld >> button) & 1u;
    if (was ? amount >= RELEASE_THRESHOLD : amount > PRESS_THRESHOLD) held |= 1u << button;
}

bool inputInit()
{
#ifdef SW_PS4
    if (scePadInit() < 0) logf("scePadInit failed");
    int32_t user = 0;
    if (sceUserServiceGetInitialUser(&user) >= 0) userId = user;
    padHandle = scePadOpen(userId, 0, 0, nullptr);
    if (padHandle < 0) logf("scePadOpen failed: 0x%08x", (unsigned)padHandle);
#endif
    return true;
}

InputState inputPoll()
{
    InputState out;
    uint32_t held = 0;

    SDL_Event ev;
    while (SDL_PollEvent(&ev))
        if (ev.type == SDL_QUIT) out.quit = true;

#ifdef SW_PS4
    // While the system keyboard is open it owns the controller: don't read the pad at all
    if (padHandle >= 0 && !padPaused) {
        OrbisPadData pad;
        memset(&pad, 0, sizeof pad);
        if (scePadReadState(padHandle, &pad) >= 0 && pad.connected) {
            static const struct { uint32_t mask; int btn; } MAP[] = {
                {ORBIS_PAD_BUTTON_CROSS, BTN_CROSS}, {ORBIS_PAD_BUTTON_CIRCLE, BTN_CIRCLE},
                {ORBIS_PAD_BUTTON_SQUARE, BTN_SQUARE}, {ORBIS_PAD_BUTTON_TRIANGLE, BTN_TRIANGLE},
                {ORBIS_PAD_BUTTON_OPTIONS, BTN_OPTIONS}, {ORBIS_PAD_BUTTON_TOUCH_PAD, BTN_TOUCHPAD},
                {ORBIS_PAD_BUTTON_L1, BTN_L1}, {ORBIS_PAD_BUTTON_R1, BTN_R1},
                {ORBIS_PAD_BUTTON_L3, BTN_L3}, {ORBIS_PAD_BUTTON_R3, BTN_R3},
                {ORBIS_PAD_BUTTON_UP, BTN_UP}, {ORBIS_PAD_BUTTON_DOWN, BTN_DOWN},
                {ORBIS_PAD_BUTTON_LEFT, BTN_LEFT}, {ORBIS_PAD_BUTTON_RIGHT, BTN_RIGHT},
            };
            for (auto& m : MAP)
                if (pad.buttons & m.mask) held |= 1u << m.btn;
            float sx = ((int)pad.leftStick.x - 128) / 127.0f;
            float sy = ((int)pad.leftStick.y - 128) / 127.0f;
            analogButton(held, BTN_STICK_LEFT, -sx);
            analogButton(held, BTN_STICK_RIGHT, sx);
            analogButton(held, BTN_STICK_UP, -sy);
            analogButton(held, BTN_STICK_DOWN, sy);
            analogButton(held, BTN_L2, pad.analogButtons.l2 / 255.0f);
            analogButton(held, BTN_R2, pad.analogButtons.r2 / 255.0f);
        }
    }
#else
    // Desktop test build: keyboard stands in for the controller.
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    static const struct { SDL_Scancode sc; int btn; } KEYS[] = {
        {SDL_SCANCODE_SPACE, BTN_CROSS}, {SDL_SCANCODE_RETURN, BTN_CROSS},
        {SDL_SCANCODE_BACKSPACE, BTN_CIRCLE}, {SDL_SCANCODE_LSHIFT, BTN_SQUARE},
        {SDL_SCANCODE_Q, BTN_TRIANGLE}, {SDL_SCANCODE_ESCAPE, BTN_OPTIONS},
        {SDL_SCANCODE_R, BTN_TOUCHPAD}, {SDL_SCANCODE_E, BTN_R1},
        {SDL_SCANCODE_UP, BTN_UP}, {SDL_SCANCODE_DOWN, BTN_DOWN},
        {SDL_SCANCODE_LEFT, BTN_LEFT}, {SDL_SCANCODE_RIGHT, BTN_RIGHT},
        {SDL_SCANCODE_W, BTN_STICK_UP}, {SDL_SCANCODE_S, BTN_STICK_DOWN},
        {SDL_SCANCODE_A, BTN_STICK_LEFT}, {SDL_SCANCODE_D, BTN_STICK_RIGHT},
    };
    for (auto& m : KEYS)
        if (k[m.sc]) held |= 1u << m.btn;
#endif

    held |= injected;
    out.held = held;
    out.pressed = held & ~prevHeld;
    prevHeld = held;
    return out;
}
