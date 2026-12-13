#pragma once
#include "core/types.h"
#include "core/constants.h"
#include "world/track.h"

namespace fs {

// A3-35: детекция прохождения ворот (эпик A9-09, docs/features/world-locations.md §4).
//
// Конвенция осей ворот (3a/3b): локальные X = ширина проёма (right),
// Y = нормаль плоскости (направление полёта по трассе), Z = вверх.
// Пересечение ищется для swept-сегмента prev→cur за шаг: знак расстояния до
// плоскости до/после, точка пересечения интерполируется, затем проверяется
// маска хит-зоны класса ворот (GateClassSpec). Направление определяется знаком
// расстояния на входе: da < 0 - дрон подлетал с тыльной стороны плоскости и
// прошёл вперёд (forward), da > 0 - пролёт в обратную сторону (backward).
//
// Хит-зона НЕ участвует в коллизии (только рама/стойки, A3-33) и учитывает
// запас на винты дрона (GATE_PASS_DRONE_MARGIN).

// Запас на радиус винтов 5" дрона, м (docs §5: DRONE_MARGIN 0.05).
constexpr f32 GATE_PASS_DRONE_MARGIN = 0.05f;
// Антидребезг: повторное срабатывание по тем же воротам не раньше 250 мс.
constexpr f32 GATE_PASS_COOLDOWN_S = 0.25f;
// Правдоподобная максимальная скорость для проверки телепорта, м/с.
constexpr f32 GATE_PASS_MAX_SPEED = 80.0f;
// Сколько событий отдаёт один шаг при скане всего сегмента
// (gate_pass_update_all); gate_pass_update по контракту - не более одного.
constexpr u32 GATE_PASS_MAX_EVENTS = 4;

enum GatePassKind : u8 {
    GATE_PASS_NONE = 0,
    GATE_PASS_FORWARD,   // пролёт в направлении трассы внутри проёма
    GATE_PASS_BACKWARD,  // пролёт в обратную сторону внутри проёма (wrong way)
    GATE_PASS_OUTSIDE    // плоскость пересечена вне проёма (near miss)
};

struct GatePassEvent {
    u32 gate;   // индекс ворот
    u8 kind;    // GatePassKind
    f32 t;      // доля swept-сегмента 0..1 до точки пересечения
    Vec3 hit;   // точка пересечения в мире
    f32 u, w;   // координаты в плоскости ворот (right, up) относительно Gate.p
};

// Маска хит-зоны (GateMask из world/structures.h) с полуразмерами проёма.
// u/w - координаты в плоскости ворот относительно Gate.p.
bool gate_aperture(u8 mask, f32 u, f32 w, f32 half_w, f32 half_h);

// Пересечение плоскости ворот отрезком from→to. Возвращает GatePassKind и
// заполняет ev (кроме ev.gate - индекс знает вызывающий). Чистая функция.
u8 gate_pass_segment(const Gate& g, const Vec3& from, const Vec3& to,
                     GatePassEvent& ev);

// Состояние детектора: ожидаемые ворота по порядку, cooldown на ворота и
// предыдущая позиция для swept-сегмента.
struct GatePassTracker {
    u32 gate_count;
    u32 next;                    // ожидаемый индекс ворот
    f32 cooldown[GATE_COUNT];     // остаток антидребезга на ворота, с
    Vec3 prev;
    bool prev_valid;
};

void gate_pass_init(GatePassTracker& t, u32 gate_count);
// Сброс прогресса и позиции (рестарт/респавн); cooldown тоже очищается.
void gate_pass_reset(GatePassTracker& t);

// Шаг детектора: pos - текущая позиция дрона, dt_s - время шага. События
// (forward/backward ожидаемых ворот) складываются в out (до max_out).
// Возвращает число событий. Телепорт/рестарт (неправдоподобно длинный
// сегмент) события не рождает - прогресс сбрасывает вызывающий слой.
// Контракт зафиксирован тестами A6-19: за шаг проверяются только next.
u32 gate_pass_update(GatePassTracker& t, const Gate* gates, const Vec3& pos,
                     f32 dt_s, GatePassEvent* out, u32 max_out);

// A3-55: шаг со сканом всего swept-сегмента. Если за один шаг дрон пересёк
// несколько ворот подряд, они обрабатываются в порядке трассы (не более
// max_out событий). Цикл ограничен числом ворот и cooldown'ом каждого -
// зацикливание невозможно. Используется лап-таймером: на лагах и высокой
// скорости гейт-события иначе теряются.
u32 gate_pass_update_all(GatePassTracker& t, const Gate* gates, const Vec3& pos,
                         f32 dt_s, GatePassEvent* out, u32 max_out);

} // namespace fs
