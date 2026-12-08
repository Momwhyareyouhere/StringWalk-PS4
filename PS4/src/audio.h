#pragma once
// Background music and button sound effect, like the PC version's AudioManager.
// Mixing runs on its own thread so audio output never slows down the game loop.
#include <cstdint>
#include <string>

namespace Audio {
bool start();                 // load the PCM assets and start the audio thread
void stop();

void playMusic();             // lobby music, looped; does nothing while muted or already playing
void stopMusic();
bool isMusicPlaying();
bool musicMuted();
void toggleMusic();           // the sound/mute button: stop and mute, or unmute and play

void playClick();             // button_click sound effect (restarts if already playing)
}
