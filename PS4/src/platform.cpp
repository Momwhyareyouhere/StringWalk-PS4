#include "platform.h"

#include <cstdarg>
#include <cstdio>

#ifdef SW_PS4
#include <orbis/AudioOut.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>
static int audioPort = -1;
static int16_t silence[256 * 2];
#else
#include <SDL2/SDL.h>
static SDL_AudioDeviceID audioDev = 0;
#endif

#ifdef SW_PS4
#include <sys/stat.h>
#endif

bool platformInit()
{
#ifdef SW_PS4
    mkdir("/data/StringWalk", 0777);
    setvbuf(stdout, nullptr, _IONBF, 0);
    int rc = sceSysmoduleLoadModule(ORBIS_SYSMODULE_FREETYPE_OL);
    if (rc < 0) logf("FreeType module load: 0x%08x", (unsigned)rc);
    rc = sceUserServiceInitialize(nullptr);
    if (rc < 0) logf("UserService init: 0x%08x (continuing)", (unsigned)rc);
#endif
    logf("StringWalk starting");
    return true;
}

uint64_t nowMicros()
{
#ifdef SW_PS4
    return (uint64_t)sceKernelGetProcessTime();
#else
    return (uint64_t)SDL_GetPerformanceCounter() * 1000000ull / (uint64_t)SDL_GetPerformanceFrequency();
#endif
}

void sleepMicros(uint64_t us)
{
    if (!us) return;
#ifdef SW_PS4
    sceKernelUsleep((unsigned)us);
#else
    SDL_Delay((unsigned)(us / 1000));
#endif
}

void logf(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    printf("[StringWalk] %s\n", buf);
#ifdef SW_PS4
    // Also keep a log file on the console (read it over FTP: /data/StringWalk/log.txt)
    static bool truncated = false;
    FILE* f = fopen("/data/StringWalk/log.txt", truncated ? "a" : "w");
    if (f) {
        truncated = true;
        fprintf(f, "[%llu ms] %s\n", (unsigned long long)(nowMicros() / 1000), buf);
        fclose(f);
    }
#endif
}

bool audioOpen()
{
#ifdef SW_PS4
    if (audioPort > 0) return true;
    if (sceAudioOutInit() < 0) logf("sceAudioOutInit failed (continuing)");
    audioPort = sceAudioOutOpen(ORBIS_USER_SERVICE_USER_ID_SYSTEM, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN,
                                0, 256, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (audioPort <= 0) {
        logf("sceAudioOutOpen failed: 0x%08x", (unsigned)audioPort);
        audioPort = -1;
        return false;
    }
#else
    if (audioDev) return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        logf("SDL_InitSubSystem(AUDIO) failed: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want = {};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    audioDev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (!audioDev) {
        logf("SDL_OpenAudioDevice failed: %s", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(audioDev, 0);
#endif
    return true;
}

void audioWrite(const int16_t* frames, int frameCount)
{
    if (frameCount <= 0) return;
#ifdef SW_PS4
    if (audioPort <= 0) { sleepMicros((uint64_t)frameCount * 1000000ull / 48000ull); return; }
    // sceAudioOutOutput() with NULL waits for the previous buffer to finish; the audio
    // layer always submits grains of 256 frames.
    sceAudioOutOutput(audioPort, nullptr);
    if (frames) sceAudioOutOutput(audioPort, frames);
    else sceAudioOutOutput(audioPort, silence);
#else
    if (!audioDev) { sleepMicros((uint64_t)frameCount * 1000000ull / 48000ull); return; }
    const Uint32 bytes = (Uint32)frameCount * 4;
    while (SDL_GetQueuedAudioSize(audioDev) > bytes * 4) SDL_Delay(1);
    if (frames) SDL_QueueAudio(audioDev, frames, bytes);
    else {
        static const int16_t zero[1024 * 2] = {};
        SDL_QueueAudio(audioDev, zero, bytes);
    }
#endif
}

void audioClose()
{
#ifdef SW_PS4
    if (audioPort > 0) {
        sceAudioOutOutput(audioPort, nullptr);
        sceAudioOutClose(audioPort);
    }
    audioPort = -1;
#else
    if (audioDev) SDL_CloseAudioDevice(audioDev);
    audioDev = 0;
#endif
}
