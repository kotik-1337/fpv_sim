#include "world/lap.h"
#include "world/structures.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>

namespace fs {

namespace {

// Копия ворот трассы: Track живёт в sim-слое, а таймеру нужен доступ каждый
// кадр (POD без heap, 100 ворот ≈ 2.8 КБ BSS).
Gate g_gates[GATE_COUNT];
u32 g_gate_count = 0;

u32 g_next = 0;       // ожидаемые ворота
u32 g_lap = 0;        // номер круга (0 до старта)
f32 g_cur_s = 0.0f;   // время текущего круга
f32 g_best_s = 0.0f;
bool g_has_best = false;
bool g_running = false;

Vec3 g_prev = {0.0f, 0.0f, 0.0f};
bool g_prev_valid = false;

// Рестарт дрона (R) телепортирует его на спавн: отличаем от полёта по
// скачку позиции за кадр (максимум скорости ~40 м/с при dt ≤ 0.1 с даёт ≤ 4 м).
constexpr f32 LAP_TELEPORT_M = 12.0f;
constexpr f32 LAP_MAX_DT = 0.25f;

void reset_progress() {
    g_next = 0;
    g_lap = 0;
    g_cur_s = 0.0f;
    g_running = false;
}

} // namespace

bool lap_gate_cross(const Gate& g, const Vec3& from, const Vec3& to) {
    const Quat inv = q_conj(g.q);
    const Vec3 a = q_rotate(inv, v3_sub(from, g.p));
    const Vec3 b = q_rotate(inv, v3_sub(to, g.p));
    // Только в направлении полёта (+Y локально): обратное пересечение не считается.
    if (!(a.y < 0.0f && b.y >= 0.0f)) return false;
    const f32 dy = b.y - a.y;
    const f32 t = (dy > 1e-6f) ? (-a.y / dy) : 0.0f;
    const f32 x = a.x + (b.x - a.x) * t;
    const f32 z = a.z + (b.z - a.z) * t;

    const GateSpec spec = gate_archetype_spec(g.type & 3u);
    f32 z_lo, z_hi;
    if ((g.type & 3u) == GATE_ARCH_SQUARE || (g.type & 3u) == GATE_ARCH_ARCH) {
        // Рама/арка стоят на земле: проём от земли (p.z ниже центра) до half_h над p.
        z_lo = -(g.p.z + 0.5f);
        z_hi = spec.half_h + 0.5f;
    } else {
        // Кольца центрированы в p, радиус half_w.
        z_lo = -spec.half_w - 0.5f;
        z_hi = spec.half_w + 0.5f;
    }
    // Запас 0.6 м по ширине: дрон имеет радиус винтов и не проходит точно по оси.
    return std::fabs(x) <= spec.half_w + 0.6f && z >= z_lo && z <= z_hi;
}

void lap_init(const Track& track) {
    g_gate_count = track.gate_count < GATE_COUNT ? track.gate_count : GATE_COUNT;
    for (u32 i = 0; i < g_gate_count; ++i) g_gates[i] = track.gate[i];
    reset_progress();
    g_best_s = 0.0f;
    g_has_best = false;
    g_prev_valid = false;
}

void lap_restart() {
    reset_progress();
    g_prev_valid = false;
}

void lap_update(const Vec3& pos, f32 dt_s) {
    if (!(dt_s > 0.0f) || dt_s != dt_s) dt_s = 0.0f;
    if (dt_s > LAP_MAX_DT) dt_s = LAP_MAX_DT;

    if (!g_prev_valid) {
        g_prev = pos;
        g_prev_valid = true;
        return;
    }

    // Телепорт (рестарт R) или смена трассы: начинаем круг заново.
    if (v3_len(v3_sub(pos, g_prev)) > LAP_TELEPORT_M) {
        reset_progress();
        g_prev = pos;
        return;
    }

    if (g_running) g_cur_s += dt_s;

    if (g_gate_count > 0 && g_next < g_gate_count &&
        lap_gate_cross(g_gates[g_next], g_prev, pos)) {
        if (g_next == 0) {
            // Старт/финиш gate[0]: завершаем предыдущий круг, начинаем новый.
            if (g_running) {
                if (!g_has_best || g_cur_s < g_best_s) {
                    g_best_s = g_cur_s;
                    g_has_best = true;
                }
            }
            g_running = true;
            g_cur_s = 0.0f;
            ++g_lap;
        }
        g_next = (g_next + 1u) % g_gate_count;
    }

    g_prev = pos;
}

LapInfo lap_info() {
    LapInfo out;
    out.lap = g_lap;
    out.next_gate = g_next;
    out.current_s = g_cur_s;
    out.best_s = g_best_s;
    out.has_best = g_has_best;
    out.running = g_running;
    out.enabled = g_gate_count > 0;
    return out;
}

} // namespace fs
