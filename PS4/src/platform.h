#pragma once
// Build switches: the PS4 build defines SW_PS4 (see Makefile). The desktop build (make host)
// is only for testing the port on a PC.

#ifdef SW_PS4
#define SW_ASSET_ROOT "/app0/assets/"
#else
#define SW_ASSET_ROOT "assets/"
#endif

// The console always outputs 1080p; everything is drawn into a framebuffer of this size.
static const int SCREEN_W = 1920;
static const int SCREEN_H = 1080;

// The PC version's menus are laid out for an 800x600 window; on a TV they are drawn 1.5x bigger.
static const float UI_SCALE = 1.5f;

#include <stdint.h>
#include <string>
inline std::string assetPath(const std::string& rel) { return std::string(SW_ASSET_ROOT) + rel; }

// Overall platform init (FreeType/UserService on PS4, logging on both).
bool platformInit();
uint64_t nowMicros();
void sleepMicros(uint64_t us);
void logf(const char* fmt, ...);

// Raw PCM output: 48 kHz, stereo, signed 16-bit interleaved.
// writeAudio blocks until the previous grain has been played.
bool audioOpen();
void audioWrite(const int16_t* frames, int frameCount);
void audioClose();
