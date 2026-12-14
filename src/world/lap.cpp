#include "world/lap.h"
#include "world/gate_pass.h"
#include "world/structures.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>

namespace fs {

namespace {

// Копия ворот трассы в порядке активного маршрута: Track живёт в sim-слое, а
// таймеру нужен доступ каждый кадр (POD без heap, 100 ворот ≈ 2.8 КБ BSS).
// A3-58: логический индекс i = i-е ворота маршрута (route[i]); без маршрута -
// прежний порядок Track::gate.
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
// скачку позиции за кадр. Минимальный порог 12 м; на длинном шаге он
// растёт до GATE_PASS_MAX_SPEED·dt (A6-19-3), чтобы правдоподобный полёт
// на лагах не сбрасывал круг.
constexpr f32 LAP_TELEPORT_M = 12.0f;
constexpr f32 LAP_MAX_DT = 0.25f;
constexpr f32 FLASH_PASS_S = 0.25f;    // A3-37: белая 100 мс → зелёная 150 мс
constexpr f32 FLASH_WRONG_S = 0.30f;
constexpr f32 PI_F = 3.14159265f;

// A3-37: состояние индикации.
u8 g_gate_passed[GATE_COUNT];   // пройдены в текущем круге
u32 g_flash_gate = 0;
f32 g_flash_s = 0.0f;
u8 g_flash_kind = GATE_PASS_FORWARD;
f32 g_anim_s = 0.0f;            // время анимации (пульс NEXT 1 Гц)
Vec3 g_last_pos = {0.0f, 0.0f, 0.0f};

// A6-19-4: индекс ворот, закрывающих сплит k (последние ворота сектора).
// Формула ((k+1)·N)/LAP_MAX_SPLITS − 1 для N < LAP_MAX_SPLITS вырождалась в
// u32 0 − 1 = 0xFFFFFFFF (чтение g_split_cur[0xFFFFFFFF] → SEGV в lap_info).
// Теперь при короткой трассе сплит клампится к первым воротам, при N == 0
// сплита нет.
u32 split_gate(u32 k, u32 gate_count) {
    if (gate_count == 0 || k >= LAP_MAX_SPLITS) return LAP_MAX_SPLITS;
    const u32 end = ((k + 1u) * gate_count) / LAP_MAX_SPLITS;
    return (end > 0u) ? (end - 1u) : 0u;
}

void clear_passed() {
    for (u32 i = 0; i < GATE_COUNT; ++i) g_gate_passed[i] = 0;
}

void clear_split_cur() {
    for (u32 i = 0; i < GATE_COUNT; ++i) g_split_cur[i] = 0.0f;
}

void reset_progress() {
    g_lap = 0;
    g_cur_s = 0.0f;
    g_running = false;
    clear_split_cur();
    clear_passed();
    g_flash_s = 0.0f;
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
    if (ev.kind == GATE_PASS_BACKWARD) {
        // A3-37: красная вспышка WRONG, прогресс не меняется.
        g_flash_gate = ev.gate;
        g_flash_kind = GATE_PASS_BACKWARD;
        g_flash_s = FLASH_WRONG_S;
        return;
    }
    if (ev.kind != GATE_PASS_FORWARD) return;

    // A3-37: вспышка PASS на пройденных воротах.
    g_flash_gate = ev.gate;
    g_flash_kind = GATE_PASS_FORWARD;
    g_flash_s = FLASH_PASS_S;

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
        clear_passed();
        g_gate_passed[0] = 1;
        return;
    }
    g_gate_passed[ev.gate] = 1;
    if (!g_running) return;
    g_split_cur[ev.gate] = event_s;
    // A6-19-1: g_split_best индексируется номером ВОРОТ (finish_lap копирует
    // g_split_cur целиком), поэтому дельта читается по тем же воротам, а не
    // по номеру сплита: раньше split 0 сравнивался с g_split_best[0], где
    // лежит время лучшего круга, и HUD показывал неверные «впереди/сзади».
    if (g_has_best_split && g_split_best[ev.gate] > 0.0f) {
        g_delta_s = event_s - g_split_best[ev.gate];
        g_has_delta = true;
    }
}

} // namespace

u32 lap_split_for_gate(u32 gate, u32 gate_count) {
    if (gate_count == 0) return LAP_MAX_SPLITS;
    for (u32 k = 0; k < LAP_MAX_SPLITS; ++k) {
        if (gate == split_gate(k, gate_count)) return k;
    }
    return LAP_MAX_SPLITS;
}

bool lap_gate_cross(const Gate& g, const Vec3& from, const Vec3& to) {
    GatePassEvent ev;
    return gate_pass_segment(g, from, to, ev) == GATE_PASS_FORWARD;
}

void lap_init(const Track& track) {
    const u32 gate_count = track.gate_count < GATE_COUNT ? track.gate_count : GATE_COUNT;

    // A3-58: активный маршрут (docs §7.1). Если route[] валиден - ворота
    // копируются в порядке облёта: детекция (gate_pass), FSM, сплиты и HUD
    // дальше работают по логическим индексам 0..route_count-1 без правок.
    // Невалидный маршрут (индекс вне диапазона, дубликат) - прежний режим.
    u32 n = gate_count;
    bool routed = false;
    if (track.route_count > 0 && track.route_count <= ROUTE_MAX) {
        bool seen[GATE_COUNT] = {false};
        bool ok = true;
        for (u32 i = 0; i < track.route_count; ++i) {
            const u32 g = track.route[i];
            if (g >= gate_count || seen[g]) { ok = false; break; }
            seen[g] = true;
        }
        if (ok) { n = track.route_count; routed = true; }
    }
    g_gate_count = n;
    for (u32 i = 0; i < n; ++i) {
        const u32 g = routed ? static_cast<u32>(track.route[i]) : i;
        g_gates[i] = track.gate[g];
    }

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

    // A3-37: анимация пульса NEXT и затухание вспышек идут по тикам.
    g_anim_s += dt_s;
    if (g_flash_s > 0.0f)
        g_flash_s = (g_flash_s > dt_s) ? g_flash_s - dt_s : 0.0f;
    g_last_pos = pos;

    // Телепорт (рестарт R) или смена трассы: начинаем круг заново. Порог
    // согласован с правдоподобием gate_pass (A6-19-3): за шаг dt дрон может
    // пролететь до GATE_PASS_MAX_SPEED·dt, и это не телепорт; минимум -
    // LAP_TELEPORT_M (рестарт на спавн всегда дальше).
    const f32 teleport_m = std::fmax(LAP_TELEPORT_M, GATE_PASS_MAX_SPEED * dt_s);
    if (g_pass.prev_valid && v3_len(v3_sub(pos, g_pass.prev)) > teleport_m) {
        reset_progress();
        gate_pass_reset(g_pass);
    }

    // A3-55: скан всего сегмента - за один длинный шаг дрон может пройти
    // несколько ворот подряд; события возвращаются в порядке трассы.
    GatePassEvent events[GATE_PASS_MAX_EVENTS];
    const u32 n = gate_pass_update_all(g_pass, g_gates, pos, dt_s,
                                       events, GATE_PASS_MAX_EVENTS);
    f32 base_s = g_cur_s;   // время круга к началу шага
    f32 origin_t = 0.0f;    // t старта текущего круга внутри шага
    bool lap_started = false;
    for (u32 i = 0; i < n; ++i) {
        on_event(events[i], base_s + (events[i].t - origin_t) * dt_s);
        if (events[i].kind == GATE_PASS_FORWARD && events[i].gate == 0) {
            // Новый круг начинается в момент события: время следующих
            // событий шага считаем от него, current_s стартует с нуля.
            lap_started = true;
            base_s = 0.0f;
            origin_t = events[i].t;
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
        // A6-19-4: split_gate всегда возвращает индекс в [0, N−1].
        const u32 gate = split_gate(k, g_gate_count);
        out.split_s[k] = (g_gate_count > 0) ? g_split_cur[gate] : 0.0f;
        out.best_split_s[k] = (g_gate_count > 0) ? g_split_best[gate] : 0.0f;
        if (out.split_s[k] > 0.0f) ++out.split_count;
    }
    return out;
}

// ── A3-37: индикация ─────────────────────────────────────────────────
const char* gate_state_name(u8 state) {
    switch (state) {
    case GATE_STATE_NEXT:   return "NEXT";
    case GATE_STATE_PASSED: return "PASSED";
    case GATE_STATE_WRONG:  return "WRONG";
    case GATE_STATE_FINISH: return "FINISH";
    default:               return "LOCKED";
    }
}

// A3-34: цвет состояния из общей палитры (0..255 для HUD/оверлея).
void set_ind_color(GateIndicator& o, GateState st) {
    const Vec3 c = gate_state_color(st);
    o.r = static_cast<u8>(clampf(c.x, 0.0f, 1.0f) * 255.0f + 0.5f);
    o.g = static_cast<u8>(clampf(c.y, 0.0f, 1.0f) * 255.0f + 0.5f);
    o.b = static_cast<u8>(clampf(c.z, 0.0f, 1.0f) * 255.0f + 0.5f);
}

GateIndicator lap_gate_indicator(u32 gate) {
    GateIndicator o;
    o.state = GATE_STATE_LOCKED;
    o.approach = true;
    o.glow = 0.25f;
    set_ind_color(o, GATE_STATE_LOCKED);
    if (gate >= g_gate_count) return o;

    if (gate == g_pass.next) {
        if (g_running && gate == 0) {
            o.state = GATE_STATE_FINISH;
            set_ind_color(o, GATE_STATE_FINISH);
            o.glow = 1.0f;
        } else {
            o.state = GATE_STATE_NEXT;
            const Gate& g = g_gates[gate];
            const Vec3 n = q_rotate(g.q, Vec3{0.0f, 1.0f, 0.0f});
            const f32 da = v3_dot(n, v3_sub(g_last_pos, g.p));
            o.approach = da < 0.0f;            // с правильной стороны
            // С обратной стороны NEXT красный (цвет WRONG из палитры A3-34).
            set_ind_color(o, o.approach ? GATE_STATE_NEXT : GATE_STATE_WRONG);
            const f32 pulse = 0.7f + 0.3f * std::sin(2.0f * PI_F * g_anim_s);  // 1 Гц
            const f32 dist = v3_len(v3_sub(g_last_pos, g.p));
            const f32 near_k = clampf(1.0f - dist / 40.0f, 0.35f, 1.0f);
            o.glow = pulse * near_k;
        }
    } else if (g_gate_passed[gate]) {
        o.state = GATE_STATE_PASSED;
        set_ind_color(o, GATE_STATE_PASSED);
        o.glow = 0.3f;
    }

    // Вспышка перекрывает базовое состояние своих ворот.
    if (g_flash_s > 0.0f && g_flash_gate == gate) {
        if (g_flash_kind == GATE_PASS_BACKWARD) {
            o.state = GATE_STATE_WRONG;
            set_ind_color(o, GATE_STATE_WRONG);
            o.glow = g_flash_s / FLASH_WRONG_S;
        } else {
            const f32 age = FLASH_PASS_S - g_flash_s;
            o.glow = g_flash_s / FLASH_PASS_S;
            if (age < 0.1f) { o.r = 255; o.g = 255; o.b = 255; }   // белая 100 мс
            else            { set_ind_color(o, GATE_STATE_NEXT); } // зелёная 150 мс
        }
    }
    return o;
}

u32 lap_flash_gate() {
    return (g_flash_s > 0.0f) ? g_flash_gate : 0xFFFFFFFFu;
}

f32 lap_flash() {
    const f32 base = (g_flash_kind == GATE_PASS_BACKWARD) ? FLASH_WRONG_S : FLASH_PASS_S;
    return (g_flash_s > 0.0f) ? clampf(g_flash_s / base, 0.0f, 1.0f) : 0.0f;
}

u8 lap_flash_kind() { return g_flash_kind; }

u32 lap_gate_count() { return g_gate_count; }

const Gate* lap_gate(u32 index) {
    return (index < g_gate_count) ? &g_gates[index] : nullptr;
}

} // namespace fs
