#include "audio/synth.h"
#include "audio/wavetable.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Энергия блока: отличает звучащий голос от остаточного шума мотора.
static f32 energy(const f32* b, u32 n) {
    f32 e = 0.0f;
    for (u32 i = 0; i < n; ++i) e += b[i] * b[i];
    return e;
}

int main() {
    for (u32 m = 0; m < WT_MIPS; ++m) {
        const f32* wt = wavetable(m);
        CHECK(wt != nullptr);
        f32 e = 0.0f;
        for (u32 i = 0; i < WT_SAMPLES; ++i) {
            CHECK(std::isfinite(wt[i]));
            CHECK(std::fabs(wt[i]) < 2.0f);
            e += wt[i] * wt[i];
        }
        CHECK(e > 1.0f);
    }
    const f32 rpm[4] = {1500, 1500, 1500, 1500};
    const f32 thr[4] = {0.4f, 0.4f, 0.4f, 0.4f};
    audio_set_motors(rpm, thr, 5.0f);
    audio_impact(0.3f);
    CHECK(audio_underruns() == 0);

    // ── A5-23: режимы и имена ────────────────────────────────────────
    CHECK(audio_gate_sfx() == GATE_SFX_DEFAULT);
    CHECK(audio_gate_sfx() == GATE_SFX_PING);          // дефолт - включено
    CHECK(std::strcmp(audio_gate_sfx_name(GATE_SFX_NONE), "NONE") == 0);
    CHECK(std::strcmp(audio_gate_sfx_name(GATE_SFX_SWOOSH), "SWOOSH") == 0);
    CHECK(std::strcmp(audio_gate_sfx_name(GATE_SFX_PING), "PING") == 0);
    audio_set_gate_sfx(GATE_SFX_PING + 7);             // clamp
    CHECK(audio_gate_sfx() == GATE_SFX_PING);

    // Мотор замолкает: дальше проверяем только звуки ворот.
    static f32 buf[16384];
    const f32 zero[4] = {0, 0, 0, 0};
    audio_set_motors(zero, zero, 0.0f);
    audio_render(buf, 1024);                           // прогрев шумового фильтра

    // ── NONE: события не копятся и не звучат ─────────────────────────
    audio_set_gate_sfx(GATE_SFX_NONE);
    audio_gate_pass();
    audio_gate_wrong();
    CHECK(audio_gate_pending() == 0);
    CHECK(audio_gate_pending_kind() == 255);           // пусто
    audio_render(buf, 2048);
    CHECK(energy(buf, 2048) < 0.1f);                   // только остаточный шум

    // ── PING: PASS звучит и затухает ─────────────────────────────────
    audio_set_gate_sfx(GATE_SFX_PING);
    audio_gate_pass();
    CHECK(audio_gate_pending() == 1);
    CHECK(audio_gate_pending_kind() == AUDIO_GATE_EV_PASS);
    audio_render(buf, 4096);
    CHECK(energy(buf, 4096) > 0.5f);                   // тон слышен
    CHECK(audio_gate_pending() == 0);                  // событие забрано
    audio_render(buf, 16384);                         // голос доигрывает
    audio_render(buf, 2048);
    CHECK(energy(buf, 2048) < 0.1f);                   // и глохнет

    // ── SWOOSH: альтернативный звук PASS ─────────────────────────────
    audio_set_gate_sfx(GATE_SFX_SWOOSH);
    audio_gate_pass();
    audio_render(buf, 4096);
    CHECK(energy(buf, 4096) > 0.2f);
    audio_render(buf, 16384);

    // ── WRONG: приоритет и вытеснение ожидающих PASS ────────────────
    audio_set_gate_sfx(GATE_SFX_PING);
    audio_gate_pass();
    audio_gate_pass();
    audio_gate_wrong();
    CHECK(audio_gate_pending() == 1);                  // PASS отменены
    CHECK(audio_gate_pending_kind() == AUDIO_GATE_EV_WRONG);
    audio_render(buf, 4096);
    CHECK(energy(buf, 4096) > 0.2f);                   // дребезг слышен
    audio_render(buf, 16384);

    // ── Лимит очереди: серия PASS не плодит голоса без границы ──────
    for (u32 i = 0; i < 10; ++i) audio_gate_pass();
    CHECK(audio_gate_pending() == AUDIO_GATE_EVENTS_MAX);
    for (u32 i = 0; i < 4; ++i) audio_render(buf, 16384);   // доигрывают все
    CHECK(audio_gate_pending() == 0);

    if (failures) { std::printf("test_audio: FAILED (%d)\n", failures); return 1; }
    std::printf("test_audio: PASS\n");
    return 0;
}
