#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <pspkernel.h>
#include <pspaudio.h>
#include "SoundSYS.hpp"
#include "jar_xm.h"

struct WavSound {
    const uint8_t* pcm;
    uint32_t length;
    uint32_t sampleRate;
};

struct ActiveVoice {
    const WavSound* snd;
    float pos;
    float step;
    bool active;
};

#define MAX_VOICES 8
#define AUDIO_SAMPLES 1024
#define SFX_VARIANTS 4
#define MUSIC_COUNT 2
#define SILENCE_SAMPLES (44100 * 60)

static ActiveVoice voices[MAX_VOICES];
static int audioChannel = -1;
// ---- mixing levels (the old mix added full-scale SFX on top of loud music and hard-clipped) ----
#define MUSIC_GAIN 11000.0f   // float music (-1..1) -> 16-bit
#define SFX_GAIN   0.45f      // per-voice SFX volume

// Smooth limiter: linear up to the knee, then eases towards full scale and never exceeds it,
// so overlapping sounds compress instead of hard-clipping (the crackle/distortion).
static inline int16_t softLimit(float x) {
    const float knee = 22000.0f;
    const float room = 32767.0f - knee;
    float a = x < 0.0f ? -x : x;
    if (a > knee) {
        float e = a - knee;
        a = knee + room * (e / (e + room));
    }
    return (int16_t)(x < 0.0f ? -a : a);
}

static int audioThreadId = -1;
static volatile bool audioRunning = false;

static WavSound sfxGrass[SFX_VARIANTS];
static WavSound sfxStone[SFX_VARIANTS];
static WavSound sfxClick;
static jar_xm_context_t* xmCtx = nullptr;      // song currently playing (owned by audio thread)
static int silenceSamplesLeft = 0;

// ---- streaming-by-demand music: only the song being played lives in RAM ----
static const char* const MUSIC_FILES[MUSIC_COUNT] = { "audio/music/MINECRAFT.xm", "audio/music/SWEDEN.xm" };

// Nothing audio is compiled into the EBOOT. Files are looked up in:
//   1) the folder that contains EBOOT.PBP   (e.g. ms0:/PSP/GAME/Minecraft/audio/...)
//   2) ms0:/minecraft/                       (e.g. ms0:/minecraft/audio/...)
static const char* const FALLBACK_BASE = "ms0:/minecraft/";
static char baseDir[256] = "";

enum { LOAD_IDLE = 0, LOAD_REQUESTED, LOAD_DONE };
static volatile int loadState = LOAD_IDLE;
static volatile int loadTrack = 0;
static jar_xm_context_t* volatile readyCtx = nullptr;   // filled by loader thread
static int loaderThreadId = -1;

static jar_xm_context_t* loadMusicFromDir(const char* dir, const char* file) {
    char path[320];
    std::snprintf(path, sizeof(path), "%s%s", dir, file);

    FILE* f = std::fopen(path, "rb");
    if (!f) return nullptr;

    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) { std::fclose(f); return nullptr; }

    char* data = (char*)std::malloc((size_t)size);
    if (!data) { std::fclose(f); return nullptr; }

    size_t got = std::fread(data, 1, (size_t)size, f);
    std::fclose(f);

    jar_xm_context_t* ctx = nullptr;
    if (got == (size_t)size) {
        if (jar_xm_create_context_safe(&ctx, data, (size_t)size, 44100) != 0) {
            ctx = nullptr;   // jar_xm may leave a stale pointer on failure
        }
    }
    std::free(data);         // the context holds its own copy of everything it needs

    if (ctx) jar_xm_set_max_loop_count(ctx, 1);
    return ctx;
}

static jar_xm_context_t* loadMusic(int track) {
    const char* file = MUSIC_FILES[track];
    jar_xm_context_t* ctx = nullptr;
    if (baseDir[0]) ctx = loadMusicFromDir(baseDir, file);
    if (!ctx)       ctx = loadMusicFromDir(FALLBACK_BASE, file);
    return ctx;
}

static int loaderThread(SceSize args, void* argp) {
    while (audioRunning) {
        if (loadState == LOAD_REQUESTED) {
            readyCtx = loadMusic(loadTrack);   // may be null if file missing/invalid
            loadState = LOAD_DONE;
        } else {
            sceKernelDelayThread(100 * 1000);
        }
    }
    return 0;
}

static WavSound parseWav8Bit(const unsigned char* data, unsigned int size) {
    WavSound w = { nullptr, 0, 8000 };
    if (size < 44) return w;

    uint32_t sr = (uint32_t)(*(data + 24)) | ((uint32_t)(*(data + 25)) << 8) |
                  ((uint32_t)(*(data + 26)) << 16) | ((uint32_t)(*(data + 27)) << 24);
    if (sr > 0) w.sampleRate = sr;

    uint32_t offset = 12;
    while (offset + 8 <= size) {
        uint32_t chunkSize = (uint32_t)(*(data + offset + 4)) | ((uint32_t)(*(data + offset + 5)) << 8) |
                             ((uint32_t)(*(data + offset + 6)) << 16) | ((uint32_t)(*(data + offset + 7)) << 24);
        if (std::memcmp(data + offset, "data", 4) == 0) {
            w.pcm = data + offset + 8;
            w.length = (offset + 8 + chunkSize <= size) ? chunkSize : (size - offset - 8);
            break;
        }
        offset += 8 + chunkSize;
    }
    return w;
}

// Reads a whole (small) file into memory; the buffer is kept for the lifetime of the game.
static unsigned char* readWholeFile(const char* dir, const char* rel, unsigned int* outSize) {
    char path[320];
    std::snprintf(path, sizeof(path), "%s%s", dir, rel);
    FILE* f = std::fopen(path, "rb");
    if (!f) return nullptr;

    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) { std::fclose(f); return nullptr; }

    unsigned char* data = (unsigned char*)std::malloc((size_t)size);
    if (data && std::fread(data, 1, (size_t)size, f) != (size_t)size) {
        std::free(data);
        data = nullptr;
    }
    std::fclose(f);
    if (data) *outSize = (unsigned int)size;
    return data;
}

static WavSound loadWavFile(const char* rel) {
    unsigned int size = 0;
    unsigned char* data = nullptr;
    if (baseDir[0]) data = readWholeFile(baseDir, rel, &size);
    if (!data)      data = readWholeFile(FALLBACK_BASE, rel, &size);
    if (!data) {
        WavSound none = { nullptr, 0, 8000 };   // missing file -> silent sound, never a crash
        return none;
    }
    return parseWav8Bit(data, size);
}

static void triggerSound(const WavSound& snd) {
    if (!snd.pcm || snd.length == 0) return;

    for (int i = 0; i < MAX_VOICES; i++) {
        if (!voices[i].active) {
            voices[i].snd = &snd;
            voices[i].pos = 0.0f;
            voices[i].step = (float)snd.sampleRate / 44100.0f;
            voices[i].active = true;
            return;
        }
    }
}

static int audioThread(SceSize args, void* argp) {
    static int16_t __attribute__((aligned(64))) outBuf[AUDIO_SAMPLES * 2];
    static float xmBuf[AUDIO_SAMPLES * 2];

    while (audioRunning) {
        // pick up a song the loader thread has finished
        if (loadState == LOAD_DONE) {
            xmCtx = readyCtx;
            readyCtx = nullptr;
            loadState = LOAD_IDLE;
            if (!xmCtx) silenceSamplesLeft = SILENCE_SAMPLES;   // load failed: retry later
        }

        if (xmCtx) {
            if (jar_xm_get_loop_count(xmCtx) > 0) {
                // song finished: unload it from RAM, wait, then load the next one on demand
                jar_xm_free_context(xmCtx);
                xmCtx = nullptr;
                silenceSamplesLeft = SILENCE_SAMPLES;
                std::memset(xmBuf, 0, sizeof(xmBuf));
            } else {
                jar_xm_generate_samples(xmCtx, xmBuf, AUDIO_SAMPLES);
            }
        } else {
            std::memset(xmBuf, 0, sizeof(xmBuf));
            if (silenceSamplesLeft > 0) {
                silenceSamplesLeft -= AUDIO_SAMPLES;
                if (silenceSamplesLeft < 0) silenceSamplesLeft = 0;
            } else if (loadState == LOAD_IDLE) {
                loadTrack = std::rand() % MUSIC_COUNT;
                loadState = LOAD_REQUESTED;
            }
        }

        for (int s = 0; s < AUDIO_SAMPLES; s++) {
            float mixL = xmBuf[s * 2]     * MUSIC_GAIN;
            float mixR = xmBuf[s * 2 + 1] * MUSIC_GAIN;

            for (int v = 0; v < MAX_VOICES; v++) {
                if (!voices[v].active) continue;

                const WavSound* snd = voices[v].snd;
                uint32_t idx = (uint32_t)voices[v].pos;
                if (idx >= snd->length) {
                    voices[v].active = false;
                    continue;
                }

                // linear interpolation (8 kHz -> 44.1 kHz) instead of nearest-sample: much less harsh/aliased
                float frac = voices[v].pos - (float)idx;
                float s0 = (float)snd->pcm[idx] - 128.0f;
                float s1 = (idx + 1 < snd->length) ? ((float)snd->pcm[idx + 1] - 128.0f) : 0.0f;
                float sample = (s0 + (s1 - s0) * frac) * 256.0f * SFX_GAIN;

                mixL += sample;
                mixR += sample;

                voices[v].pos += voices[v].step;
            }

            outBuf[s * 2]     = softLimit(mixL);
            outBuf[s * 2 + 1] = softLimit(mixR);
        }

        sceAudioOutputBlocking(audioChannel, PSP_AUDIO_VOLUME_MAX, outBuf);
    }
    return 0;
}

void SoundSYS::Init(const char* argv0) {
    // base folder = folder of EBOOT.PBP
    baseDir[0] = '\0';
    if (argv0) {
        const char* slash = std::strrchr(argv0, '/');
        if (slash) {
            size_t n = (size_t)(slash - argv0) + 1;
            if (n < sizeof(baseDir)) {
                std::memcpy(baseDir, argv0, n);
                baseDir[n] = '\0';
            }
        }
    }

    static const char* const GRASS_FILES[SFX_VARIANTS] = {
        "audio/sfx/grass/grass_dig1.wav", "audio/sfx/grass/grass_dig2.wav",
        "audio/sfx/grass/grass_dig3.wav", "audio/sfx/grass/grass_dig4.wav"
    };
    static const char* const STONE_FILES[SFX_VARIANTS] = {
        "audio/sfx/stone/stone_dig1.wav", "audio/sfx/stone/stone_dig2.wav",
        "audio/sfx/stone/stone_dig3.wav", "audio/sfx/stone/stone_dig4.wav"
    };
    for (int i = 0; i < SFX_VARIANTS; i++) {
        sfxGrass[i] = loadWavFile(GRASS_FILES[i]);
        sfxStone[i] = loadWavFile(STONE_FILES[i]);
    }
    sfxClick = loadWavFile("audio/sfx/ui_click.wav");

    silenceSamplesLeft = 0;
    loadState = LOAD_IDLE;
    readyCtx = nullptr;

    std::memset(voices, 0, sizeof(voices));

    audioChannel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, AUDIO_SAMPLES, PSP_AUDIO_FORMAT_STEREO);
    if (audioChannel >= 0) {
        audioRunning = true;
        audioThreadId = sceKernelCreateThread("audio_thread", audioThread, 0x12, 0x4000, THREAD_ATTR_USER, NULL);
        if (audioThreadId >= 0) {
            sceKernelStartThread(audioThreadId, 0, NULL);
        }
        // low priority: reading/parsing a big module must never starve the game
        loaderThreadId = sceKernelCreateThread("music_loader", loaderThread, 0x28, 0x4000, THREAD_ATTR_USER, NULL);
        if (loaderThreadId >= 0) {
            sceKernelStartThread(loaderThreadId, 0, NULL);
        }
    }
}

void SoundSYS::Term(void) {
    audioRunning = false;
    if (audioThreadId >= 0) {
        sceKernelWaitThreadEnd(audioThreadId, NULL);
        sceKernelDeleteThread(audioThreadId);
        audioThreadId = -1;
    }
    if (loaderThreadId >= 0) {
        SceUInt timeout = 2 * 1000 * 1000;   // don't hang on exit if a load is in progress
        sceKernelWaitThreadEnd(loaderThreadId, &timeout);
        sceKernelTerminateDeleteThread(loaderThreadId);
        loaderThreadId = -1;
    }
    if (audioChannel >= 0) {
        sceAudioChRelease(audioChannel);
        audioChannel = -1;
    }
    if (xmCtx) {
        jar_xm_free_context(xmCtx);
        xmCtx = nullptr;
    }
    if (readyCtx) {
        jar_xm_free_context(readyCtx);
        readyCtx = nullptr;
    }
}

SoundSYS::Material SoundSYS::materialOf(uint8_t blockId) {
    switch (blockId) {
        case 1:
        case 2:
            return MAT_GRASS;
        case 3:
            return MAT_STONE;
        default:
            return MAT_NONE;
    }
}

void SoundSYS::PlayBlock(uint8_t blockId) {
    breakplace(materialOf(blockId));
}

void SoundSYS::breakplace(Material m) {
    if (m == MAT_GRASS) {
        triggerSound(*(sfxGrass + (std::rand() % SFX_VARIANTS)));
    } else if (m == MAT_STONE) {
        triggerSound(*(sfxStone + (std::rand() % SFX_VARIANTS)));
    }
}

void SoundSYS::playClick(void) {
    triggerSound(sfxClick);
}