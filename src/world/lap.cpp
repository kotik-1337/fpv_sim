#include "world/lap.h"
#include "world/gate_pass.h"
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

// A3-35: детектор прохождения ворот - единственный источник событий.
GatePassTracker g_pass;

u32 g_lap = 0;        // номер круга (0 до старта)
f32 g_cur_s = 0.0f;   // время текущего круга
f32 g_best_s = 0.0f;
f32 g_last_s = 0.0f;  // A3-36: последний завершённый круг
bool g_has_best = false;
bool g_has_last = false;
bool g_running = false;

// A3-36: время прохода ворот в текущем и лучшем круге (для секторных сплитов
// и дельты к лучшему). Индексируется номером ворот.
f32 g_split_cur[GATE_COUNT];
f32 g_split_best[GATE_COUNT];
bool g_has_best_split = false;
f32 g_delta_s = 0.0f;
bool g_has_delta = false;

// Рестарт дрона (R) телепортирует его на спавн: отличаем от полёта по
// скачку позиции за кадр (максимум скорости ~40 м/с при dt ≤ 0.1 с даёт ≤ 4 м).
constexpr f32 LAP_TELEPORT_M = 12.0f;
constexpr f32 LAP_MAX_DT = 0.25f;

void clear_split_cur() {
    for (u32 i = 0; i < GATE_COUNT; ++i) g_split_cur[i] = 0.0f;
}

void reset_progress() {
    g_lap = 0;
    g_cur_s = 0.0f;
    g_running = false;
    clear_split_cur();
    g_delta_s = 0.0f;
    g_has_delta = false;
}

void finish_lap(f32 lap_time_s) {
    g_last_s = lap_time_s;
    g_has_last = true;
    if (g_has_best) {
        g_delta_s = lap_time_s - g_best_s;
        g_has_delta = true;
    }
    if (!g_has_best || lap_time_s < g_best_s) {
        g_best_s = lap_time_s;
        g_has_best = true;
        for (u32 i = 0; i < GATE_COUNT; ++i) g_split_best[i] = g_split_cur[i];
        g_has_best_split = true;
    }
}

// Обработка одного события детектора; event_s - интерполированное время
// события внутри шага (от начала текущего круга).
void on_event(const GatePassEvent& ev, f32 event_s) {
    if (ev.kind != GATE_PASS_FORWARD) return;
    if (ev.gate == 0) {
        // Старт/финиш: закрываем предыдущий круг (если шёл) и начинаем новый.
        if (g_running) {
            g_split_cur[0] = event_s;
            finish_lap(event_s);
        }
        g_running = true;
        g_cur_s = 0.0f;
        ++g_lap;
        clear_split_cur();
        return;
    }
    if (!g_running) return;
    g_split_cur[ev.gate] = event_s;
    const u32 split = lap_split_for_gate(ev.gate, g_gate_count);
    if (split < LAP_MAX_SPLITS && g_has_best_split && g_split_best[split] > 0.0f) {
        g_delta_s = event_s - g_split_best[split];
        g_has_delta = true;
    }
}

} // namespace

u32 lap_split_for_gate(u32 gate, u32 gate_count) {
    if (gate_count == 0) return LAP_MAX_SPLITS;
    for (u32 k = 0; k < LAP_MAX_SPLITS; ++k) {
        const u32 last = ((k + 1) * gate_count) / LAP_MAX_SPLITS - 1;
        if (gate == last) return k;
    }
    return LAP_MAX_SPLITS;
}

bool lap_gate_cross(const Gate& g, const Vec3& from, const Vec3& to) {
    GatePassEvent ev;
    return gate_pass_segment(g, from, to, ev) == GATE_PASS_FORWARD;
}

void lap_init(const Track& track) {
    g_gate_count = track.gate_count < GATE_COUNT ? track.gate_count : GATE_COUNT;
    for (u32 i = 0; i < g_gate_count; ++i) g_gates[i] = track.gate[i];
    gate_pass_init(g_pass, g_gate_count);
    reset_progress();
    g_best_s = 0.0f;
    g_last_s = 0.0f;
    g_has_best = false;
    g_has_last = false;
    for (u32 i = 0; i < GATE_COUNT; ++i) g_split_best[i] = 0.0f;
    g_has_best_split = false;
}

void lap_restart() {
    reset_progress();
    gate_pass_reset(g_pass);
}

void lap_update(const Vec3& pos, f32 dt_s) {
    if (!(dt_s > 0.0f) || dt_s != dt_s) dt_s = 0.0f;
    if (dt_s > LAP_MAX_DT) dt_s = LAP_MAX_DT;

    // Телепорт (рестарт R) или смена трассы: начинаем круг заново.
    if (g_pass.prev_valid && v3_len(v3_sub(pos, g_pass.prev)) > LAP_TELEPORT_M) {
        reset_progress();
        gate_pass_reset(g_pass);
    }

    GatePassEvent events[GATE_PASS_MAX_EVENTS];
    const u32 n = gate_pass_update(g_pass, g_gates, pos, dt_s,
                                   events, GATE_PASS_MAX_EVENTS);
    const f32 base_s = g_cur_s;
    bool lap_started = false;
    for (u32 i = 0; i < n; ++i) {
        on_event(events[i], base_s + events[i].t * dt_s);
        if (events[i].kind == GATE_PASS_FORWARD && events[i].gate == 0) {
            // Новый круг начинается в момент события: остаток шага не
            // начисляем, чтобы current_s стартовал ровно с нуля.
            lap_started = true;
        }
    }
    if (g_running) g_cur_s = lap_started ? 0.0f : g_cur_s + dt_s;
}

LapInfo lap_info() {
    LapInfo out;
    out.lap = g_lap;
    out.next_gate = g_pass.next;
    out.current_s = g_cur_s;
    out.best_s = g_best_s;
    out.has_best = g_has_best;
    out.running = g_running;
    out.enabled = g_gate_count > 0;
    out.last_s = g_last_s;
    out.has_last = g_has_last;
    out.delta_s = g_delta_s;
    out.has_delta = g_has_delta;
    out.split_count = 0;
    out.has_best_split = g_has_best_split;
    for (u32 k = 0; k < LAP_MAX_SPLITS; ++k) {
        const u32 gate = (g_gate_count > 0)
            ? ((k + 1) * g_gate_count) / LAP_MAX_SPLITS - 1 : 0;
        out.split_s[k] = g_split_cur[gate];
        out.best_split_s[k] = g_split_best[gate];
        if (out.split_s[k] > 0.0f) ++out.split_count;
    }
    return out;
}

} // namespace fs
