#pragma once
#include "core/types.h"
#include "world/track.h"

namespace fs {

// A3-06/A3-36: lap timer по воротам-триггерам трассы.
//
// Конвенция осей ворот (3a/3b, structures.cpp): X = ширина проёма,
// Y = нормаль плоскости (направление полёта), Z = вверх. Прохождение
// засчитывается при пересечении плоскости ворот в направлении +Y внутри
// проёма класса (world/gate_pass.h). Засчитываются только ожидаемые ворота
// next_gate по порядку 0..N-1: пропуск или неправильный порядок прогресс не
// дают. gate[0] помечен GATE_FLAG_START_FINISH: круг начинается и заканчивается
// на нём (полный цикл 0 → 1 → … → N-1 → 0).
//
// A3-36: помимо времени круга ведутся сплиты по воротам, лучший круг и лучшие
// сплиты, дельта к лучшему. Время события прохода интерполируется внутри шага
// (t_event = t_step_start + t·dt), поэтому круг меряется точнее частоты кадров.

// Число секторных сплитов (по одному на сектор макро-грамматики).
constexpr u32 LAP_MAX_SPLITS = SECTOR_COUNT;

struct LapInfo {
    u32 lap;        // номер круга (0, пока круг не начат)
    u32 next_gate;  // индекс ожидаемых ворот
    f32 current_s;  // время текущего круга, с
    f32 best_s;     // лучший круг, с
    bool has_best;
    bool running;   // таймер круга идёт
    bool enabled;   // в трассе есть ворота (HUD может показывать таймер)

    // A3-36: сплиты и дельта.
    f32 last_s;                      // последний завершённый круг
    bool has_last;
    f32 delta_s;                     // последний сплит минус лучший (с)
    bool has_delta;
    u32 split_count;                 // сколько секторных сплитов уже взято
    f32 split_s[LAP_MAX_SPLITS];      // сплиты текущего круга
    f32 best_split_s[LAP_MAX_SPLITS]; // сплиты лучшего круга
    bool has_best_split;
};

// Копирует геометрию ворот из Track (POD, без heap) и сбрасывает состояние.
void lap_init(const Track& track);
// Сброс текущего круга и прогресса (рестарт дрона); лучший круг сохраняется.
void lap_restart();
// Вызывать каждый кадр: pos — центр дрона, dt_s — время кадра, с.
void lap_update(const Vec3& pos, f32 dt_s);
LapInfo lap_info();

// Индекс сплита для ворот (последние ворота сектора) или LAP_MAX_SPLITS.
u32 lap_split_for_gate(u32 gate, u32 gate_count);

// ── A3-37: индикация ворот (FSM) ──────────────────────────────────────
// LOCKED - ещё не пройдены в этом круге; NEXT - ожидаемые; PASSED - пройдены;
// WRONG - кратковременная вспышка обратного пролёта; FINISH - старт/финиш,
// когда все остальные ворота круга уже пройдены.
enum GateState : u8 {
    GATE_STATE_LOCKED = 0,
    GATE_STATE_NEXT,
    GATE_STATE_PASSED,
    GATE_STATE_WRONG,
    GATE_STATE_FINISH,
    GATE_STATE_COUNT
};
const char* gate_state_name(u8 state);

// Индикация одних ворот: состояние, сторона подлёта (для NEXT), яркость
// (пульс/затухание вспышки) и цвет палитры состояний A3-34.
struct GateIndicator {
    u8 state;       // GateState
    bool approach;  // NEXT: дрон с правильной стороны плоскости (da < 0)
    f32 glow;       // 0..1
    u8 r, g, b;
};
GateIndicator lap_gate_indicator(u32 gate);

// Вспышка PASS/WRONG: ворота, остаток 0..1 и вид события (GatePassKind).
u32 lap_flash_gate();      // UINT32_MAX, если вспышки нет
f32 lap_flash();
u8 lap_flash_kind();

// Геометрия ворот, скопированная в lap_init (для 3D-подсветки хит-зоны).
u32 lap_gate_count();
const Gate* lap_gate(u32 index);

// Пересечение плоскости ворот отрезком from→to (в мировых координатах).
// true = пролёт в направлении полёта внутри проёма. Чистая функция для теста.
bool lap_gate_cross(const Gate& g, const Vec3& from, const Vec3& to);

} // namespace fs
