#include "audio/synth.h"
#include "audio/wavetable.h"
#include "core/constants.h"
#include "core/math.h"
#include <SDL.h>
#include <cstdio>

namespace fs {

namespace {
SDL_AudioDeviceID g_dev = 0;
volatile f32 g_rpm[4] = {0,0,0,0};
volatile f32 g_thr[4] = {0,0,0,0};
volatile f32 g_air = 0.0f;
volatile f32 g_impact = 0.0f;
f32 g_phase[4] = {0,0,0,0};
u32 g_noise = 0x12345678u;
f32 g_noise_lpf = 0.0f;
u32 g_underruns = 0;

f32 noise_sample() {
    g_noise ^= g_noise << 13;
    g_noise ^= g_noise >> 17;
    g_noise ^= g_noise << 5;
    return static_cast<f32>(static_cast<i32>(g_noise)) * (1.0f / 2147483648.0f);
}

void SDLCALL audio_callback(void* /*userdata*/, Uint8* stream, int len) {
    f32* out = reinterpret_cast<f32*>(stream);
    const u32 frames = static_cast<u32>(len) / static_cast<u32>(sizeof(f32));
    for (u32 i = 0; i < frames; ++i) {
        f32 sample = 0.0f;
        f32 avg_thr = 0.0f;
        for (u32 m = 0; m < 4; ++m) {
            const f32 rpm = g_rpm[m];
            const f32 thr = g_thr[m];
            avg_thr += thr * 0.25f;
            const f32 f0 = rpm * static_cast<f32>(PROP_BLADES) / 60.0f;
            // Выбор mip по частоте: чем выше тон, тем меньше гармоник
            u32 mip = 0;
            if (f0 > 900.0f) mip = 3;
            else if (f0 > 450.0f) mip = 2;
            else if (f0 > 200.0f) mip = 1;
            const f32 inc = clampf(f0 / static_cast<f32>(AUDIO_RATE),
                                   0.0f, 0.49f);
            g_phase[m] += inc;
            if (g_phase[m] >= 1.0f) g_phase[m] -= 1.0f;
            const f32 pos = g_phase[m] * WT_SAMPLES;
            const u32 i0 = static_cast<u32>(pos);
            const f32 frac = pos - static_cast<f32>(i0);
            const f32* wt = wavetable(mip);
            const f32 tone = lerp(wt[i0 & (WT_SAMPLES-1)],
                                  wt[(i0+1) & (WT_SAMPLES-1)], frac);
            const f32 chop = 1.0f + 0.15f * sinf(2.0f * PI * g_phase[m]);
            sample += tone * (0.03f + 0.22f * thr) * chop;
        }
        // Турбулентность + ветер
        const f32 n = noise_sample();
        g_noise_lpf += (n - g_noise_lpf) * 0.08f;
        sample += g_noise_lpf * (0.02f + 0.10f * avg_thr + 0.005f * g_air);
        // Удар
        if (g_impact > 1e-4f) {
            sample += n * g_impact;
            g_impact *= 0.995f;
        } else {
            g_impact = 0.0f;
        }
        out[i] = clampf(sample, -0.9f, 0.9f);
    }
    (void)g_underruns;
}
} // namespace

bool audio_init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
    SDL_AudioSpec want{};
    want.freq = AUDIO_RATE;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    SDL_AudioSpec have{};
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_dev) {
        std::fprintf(stderr, "audio init failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(g_dev, 0);
    return true;
}

void audio_shutdown() {
    if (g_dev) { SDL_CloseAudioDevice(g_dev); g_dev = 0; }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void audio_set_motors(const f32 rpm[4], const f32 throttle[4], f32 airspeed) {
    for (u32 i = 0; i < 4; ++i) {
        g_rpm[i] = rpm[i];
        g_thr[i] = throttle[i];
    }
    g_air = airspeed;
}

void audio_impact(f32 strength) {
    g_impact = clampf(strength, 0.0f, 0.8f);
}

u32 audio_underruns() { return g_underruns; }

} // namespace fs
