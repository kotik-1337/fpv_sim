#pragma once
#include "core/types.h"

namespace fs {

bool audio_init();                 // SDL audio, 44.1 кГц, один callback
void audio_shutdown();

// Вызывается из главного цикла после физики: rpm в оборотах/мин.
void audio_set_motors(const f32 rpm[4], const f32 throttle[4], f32 airspeed);
void audio_impact(f32 strength);   // короткий noise burst
u32  audio_underruns();

// ── A5-23: звук ворот ──────────────────────────────────────────────────
// Режим меняется из меню (GATE SOUND) или через API; по умолчанию PING.
// NONE выключает все звуки ворот; SWOOSH/PING выбирают звук PASS, а WRONG
// всегда низкий дребезг (BUZZ).
enum GateSfxMode : u8 {
    GATE_SFX_NONE = 0,    // выключено
    GATE_SFX_SWOOSH = 1,  // PASS: шумовой свист пролёта
    GATE_SFX_PING = 2     // PASS: короткий чистый тон (по умолчанию)
};
constexpr u8 GATE_SFX_DEFAULT = GATE_SFX_PING;
constexpr u8 GATE_SFX_COUNT = 3;

// Лимит очереди событий ворот: несколько проходов в одном кадре не
// засоряют аудиоканал; WRONG вытесняет ещё не сыгранные PASS.
constexpr u32 AUDIO_GATE_EVENTS_MAX = 3;
constexpr u8 AUDIO_GATE_EV_PASS = 0;
constexpr u8 AUDIO_GATE_EV_WRONG = 1;

void audio_set_gate_sfx(u8 mode);  // clamp к GateSfxMode; NONE чистит очередь
u8   audio_gate_sfx();
const char* audio_gate_sfx_name(u8 mode);  // "NONE"/"SWOOSH"/"PING" для HUD

// События ворот из sim-цикла (lap-индикация): PASS - пролёт вперёд,
// WRONG - обратный пролёт (приоритетнее PASS).
void audio_gate_pass();
void audio_gate_wrong();

// Состояние очереди (тесты/отладка): сколько событий ждёт синтеза и вид
// первого ожидающего (AUDIO_GATE_EV_*; 255 - очередь пуста).
u32 audio_gate_pending();
u8  audio_gate_pending_kind();

// Офлайн-рендер тем же синтезом, что в SDL callback (тесты без устройства).
void audio_render(f32* dst, u32 frames);

} // namespace fs
