#include "audio/synth.h"
#include "audio/wavetable.h"
#include "core/constants.h"
#include "core/math.h"
#include <SDL.h>
#include <cmath>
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

// A5-23: очередь событий ворот (главный поток пишет, callback читает).
// При открытом устройстве запись идёт под SDL_LockAudioDevice, поэтому
// callback не видит недописанной очереди; без устройства поток один.
volatile u8 g_gate_mode = GATE_SFX_DEFAULT;
u8 g_gate_q[AUDIO_GATE_EVENTS_MAX];
u32 g_gate_qn = 0;

// A5-23: голос звука ворот - живёт только в audio callback.
enum GateVoiceKind : u8 { GV_OFF = 0, GV_PING, GV_SWOOSH, GV_BUZZ };
struct GateVoice {
    u8 kind;    // GateVoiceKind
    f32 t;      // время звучания, с (задаёт огибающую)
    f32 phase;  // фаза осциллятора 0..1
    f32 lpf;    // НЧ-состояние шума для свиста
};
GateVoice g_gate_voice = {GV_OFF, 0.0f, 0.0f, 0.0f};

f32 noise_sample() {
    g_noise ^= g_noise << 13;
    g_noise ^= g_noise >> 17;
    g_noise ^= g_noise << 5;
    return static_cast<f32>(static_cast<i32>(g_noise)) * (1.0f / 2147483648.0f);
}

// Берёт событие из головы очереди (вызывает только audio-поток).
u8 gate_pop() {
    if (g_gate_qn == 0) return 255;
    const u8 ev = g_gate_q[0];
    for (u32 i = 1; i < g_gate_qn; ++i) g_gate_q[i - 1] = g_gate_q[i];
    --g_gate_qn;
    return ev;
}

// Кладёт событие в очередь. WRONG приоритетнее: отменяет ещё не сыгранные
// PASS и встаёт первым; PASS при полной очереди теряется (лимит).
void gate_push(u8 ev) {
    if (g_gate_mode == GATE_SFX_NONE) return;
    if (g_dev) SDL_LockAudioDevice(g_dev);
    if (ev == AUDIO_GATE_EV_WRONG) {
        g_gate_qn = 0;
        g_gate_q[g_gate_qn++] = AUDIO_GATE_EV_WRONG;
    } else if (g_gate_qn < AUDIO_GATE_EVENTS_MAX) {
        g_gate_q[g_gate_qn++] = AUDIO_GATE_EV_PASS;
    }
    if (g_dev) SDL_UnlockAudioDevice(g_dev);
}

// A5-23: один сэмпл голоса ворот. Если голос свободен - берёт событие из
// очереди: PING - чистый тон с затуханием, SWOOSH - шумовой свист,
// BUZZ - низкий дребезг при WRONG.
f32 gate_sample() {
    GateVoice& v = g_gate_voice;
    if (v.kind == GV_OFF) {
        const u8 ev = gate_pop();
        if (ev > AUDIO_GATE_EV_WRONG) return 0.0f;
        if (ev == AUDIO_GATE_EV_WRONG) v.kind = GV_BUZZ;
        else v.kind = (g_gate_mode == GATE_SFX_SWOOSH) ? GV_SWOOSH : GV_PING;
        v.t = 0.0f; v.phase = 0.0f; v.lpf = 0.0f;
    }
    const f32 dt = 1.0f / static_cast<f32>(AUDIO_RATE);
    v.t += dt;
    f32 out = 0.0f;
    if (v.kind == GV_PING) {
        // Две гармоники, мягкая атака 3 мс и экспоненциальное затухание.
        v.phase += 1318.5f * dt;
        if (v.phase >= 1.0f) v.phase -= 1.0f;
        const f32 env = clampf(v.t / 0.003f, 0.0f, 1.0f) *
                        std::exp(-v.t / 0.07f);
        out = (std::sin(2.0f * PI * v.phase) +
               0.25f * std::sin(4.0f * PI * v.phase)) * env * 0.22f;
        if (v.t >= 0.30f) v.kind = GV_OFF;
    } else if (v.kind == GV_SWOOSH) {
        // Шум через one-pole НЧ с быстро уезжающей вниз частотой среза.
        const f32 n = noise_sample();
        const f32 k = 0.04f + 0.30f * std::exp(-v.t / 0.05f);
        v.lpf += (n - v.lpf) * k;
        const f32 env = clampf(v.t / 0.01f, 0.0f, 1.0f) *
                        std::exp(-v.t / 0.08f);
        out = v.lpf * env * 0.5f;
        if (v.t >= 0.25f) v.kind = GV_OFF;
    } else {
        // BUZZ: низкий прямоугольник + шум, амплитудная модуляция 27 Гц.
        v.phase += 88.0f * dt;
        if (v.phase >= 1.0f) v.phase -= 1.0f;
        const f32 sq = (v.phase < 0.5f) ? 1.0f : -1.0f;
        const f32 n = noise_sample();
        const f32 am = 0.65f + 0.35f * std::sin(2.0f * PI * 27.0f * v.t);
        const f32 env = clampf(v.t / 0.004f, 0.0f, 1.0f) *
                        std::exp(-v.t / 0.10f);
        out = (sq * 0.7f + n * 0.3f) * am * env * 0.18f;
        if (v.t >= 0.35f) v.kind = GV_OFF;
    }
    return out;
}

// Общий синтез блока: SDL callback и офлайн-рендер (тесты) идут одним путём.
void render_block(f32* out, u32 frames) {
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
            const f32 chop = 1.0f + 0.15f * std::sin(2.0f * PI * g_phase[m]);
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
        // A5-23: звук ворот поверх мотора
        sample += gate_sample();
        out[i] = clampf(sample, -0.9f, 0.9f);
    }
    (void)g_underruns;
}

void SDLCALL audio_callback(void* /*userdata*/, Uint8* stream, int len) {
    render_block(reinterpret_cast<f32*>(stream),
                 static_cast<u32>(len) / static_cast<u32>(sizeof(f32)));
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

// ── A5-23: звук ворот ──────────────────────────────────────────────────
void audio_set_gate_sfx(u8 mode) {
    if (mode > static_cast<u8>(GATE_SFX_PING)) mode = static_cast<u8>(GATE_SFX_PING);
    if (g_dev) SDL_LockAudioDevice(g_dev);
    g_gate_mode = mode;
    if (mode == GATE_SFX_NONE) g_gate_qn = 0;   // выключили - очередь не играем
    if (g_dev) SDL_UnlockAudioDevice(g_dev);
}

u8 audio_gate_sfx() { return g_gate_mode; }

const char* audio_gate_sfx_name(u8 mode) {
    switch (mode) {
    case GATE_SFX_NONE:   return "NONE";
    case GATE_SFX_SWOOSH: return "SWOOSH";
    case GATE_SFX_PING:   return "PING";
    default:              return "?";
    }
}

void audio_gate_pass()  { gate_push(AUDIO_GATE_EV_PASS); }
void audio_gate_wrong() { gate_push(AUDIO_GATE_EV_WRONG); }

u32 audio_gate_pending() { return g_gate_qn; }

u8 audio_gate_pending_kind() {
    return (g_gate_qn > 0) ? g_gate_q[0] : 255;
}

void audio_render(f32* dst, u32 frames) {
    if (dst) render_block(dst, frames);
}

} // namespace fs
