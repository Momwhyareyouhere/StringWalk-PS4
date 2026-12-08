#include "audio.h"

#include <pthread.h>

#include <cstdio>
#include <vector>

#include "platform.h"

namespace {
std::vector<int16_t> music, click;  // interleaved stereo, 48 kHz
size_t musicPos = 0;
size_t clickPos = (size_t)-1;       // -1: not playing
bool musicPlaying = false;
bool muted = false;
volatile bool running = false;
pthread_t thread;
pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

const int GRAIN = 256;  // frames per sceAudioOutOutput call

bool loadPcm(const std::string& path, std::vector<int16_t>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { logf("audio missing: %s", path.c_str()); return false; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(size > 0 ? (size_t)size / 2 : 0);
    size_t n = out.empty() ? 0 : fread(out.data(), 2, out.size(), f);
    fclose(f);
    out.resize(n & ~(size_t)1);  // whole stereo frames
    return !out.empty();
}

void mix(int16_t* out)
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < GRAIN * 2; i++) {
        int32_t v = 0;
        if (musicPlaying && !music.empty()) {
            v += music[musicPos++];
            if (musicPos >= music.size()) musicPos = 0;  // loop forever (QMediaPlayer.Loops.Infinite)
        }
        if (clickPos < click.size()) {
            v += click[clickPos++];
        }
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    pthread_mutex_unlock(&lock);
}

void* audioThread(void*)
{
    static int16_t grain[GRAIN * 2];
    while (running) {
        mix(grain);
        audioWrite(grain, GRAIN);  // blocks until the device wants the next grain
    }
    return nullptr;
}
}  // namespace

namespace Audio {

bool start()
{
    loadPcm(assetPath("audio/music/lobby.pcm"), music);
    loadPcm(assetPath("audio/sfx/button_click.pcm"), click);
    if (!audioOpen()) return false;
    running = true;
    if (pthread_create(&thread, nullptr, audioThread, nullptr) != 0) {
        running = false;
        logf("could not start the audio thread");
        return false;
    }
    return true;
}

void stop()
{
    if (!running) return;
    running = false;
    pthread_join(thread, nullptr);
    audioClose();
}

void playMusic()
{
    pthread_mutex_lock(&lock);
    if (!muted && !musicPlaying) {
        musicPos = 0;  // a new setSource() starts the track from the beginning
        musicPlaying = true;
    }
    pthread_mutex_unlock(&lock);
}

void stopMusic()
{
    pthread_mutex_lock(&lock);
    musicPlaying = false;
    pthread_mutex_unlock(&lock);
}

bool isMusicPlaying() { return musicPlaying; }
bool musicMuted() { return muted; }

void toggleMusic()
{
    if (musicPlaying) {
        muted = true;
        stopMusic();
    } else {
        muted = false;
        playMusic();
    }
}

void playClick()
{
    pthread_mutex_lock(&lock);
    clickPos = 0;
    pthread_mutex_unlock(&lock);
}

}  // namespace Audio
