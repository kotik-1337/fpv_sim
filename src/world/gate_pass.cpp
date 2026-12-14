#include "world/gate_pass.h"
#include "world/structures.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>

namespace fs {

namespace {

// A3-55: общий скан swept-сегмента. all == false - прежний контракт
// «не более одного ворот за шаг» (gate_pass_update), all == true - все
// пересечения в порядке трассы (gate_pass_update_all).
u32 gate_pass_scan(GatePassTracker& t, const Gate* gates, const Vec3& pos,
                   f32 dt_s, GatePassEvent* out, u32 max_out, bool all) {
    if (!(dt_s > 0.0f) || dt_s != dt_s) dt_s = 0.0f;
    if (!t.prev_valid) {
        t.prev = pos;
        t.prev_valid = true;
        return 0;
    }

    for (u32 i = 0; i < t.gate_count; ++i) {
        if (t.cooldown[i] > 0.0f)
            t.cooldown[i] = (t.cooldown[i] > dt_s) ? t.cooldown[i] - dt_s : 0.0f;
    }

    u32 stored = 0;
    if (gates && t.gate_count > 0) {
        // Телепорт/рестарт: сегмент длиннее правдоподобного - события не
        // рождаются, только обновляем позицию (прогресс сбросит lap-слой).
        const f32 seg = v3_len(v3_sub(pos, t.prev));
        const f32 max_seg = (dt_s > 0.0f)
            ? GATE_PASS_MAX_SPEED * dt_s + 1.0f : 1e30f;
        if (seg <= max_seg) {
            // Порядок трассы: после пройденных ворот сразу проверяем
            // следующие по сегменту. Итераций не больше числа ворот -
            // повторно ворота не пройти (cooldown ставится в этом же шаге).
            const u32 scans = all ? t.gate_count : 1u;
            for (u32 scanned = 0; scanned < scans; ++scanned) {
                const u32 i = t.next;
                GatePassEvent ev;
                const u8 kind = gate_pass_segment(gates[i], t.prev, pos, ev);
                if (kind == GATE_PASS_FORWARD && t.cooldown[i] <= 0.0f) {
                    ev.gate = i;
                    if (stored < max_out && out) out[stored++] = ev;
                    // Cooldown - только на проход вперёд (защита от двойного
                    // срабатывания при замыкании next).
                    t.cooldown[i] = GATE_PASS_COOLDOWN_S;
                    t.next = (t.next + 1u) % t.gate_count;
                    if (stored >= max_out) break;
                } else if (kind == GATE_PASS_BACKWARD) {
                    // Обратный пролёт - WRONG-событие без прогресса; его гасит
                    // индикация, а не cooldown (иначе резкую поправку не видно).
                    ev.gate = i;
                    if (stored < max_out && out) out[stored++] = ev;
                    break;
                } else {
                    break;   // next не пересечены: дальше не пропускаем
                }
            }
        }
    }
    t.prev = pos;
    return stored;
}

} // namespace

bool gate_aperture(u8 mask, f32 u, f32 w, f32 half_w, f32 half_h) {
    if (!(half_w > 0.0f) || !(half_h > 0.0f)) return false;
    const f32 au = std::fabs(u), aw = std::fabs(w);
    switch (mask) {
    case GATE_MASK_PLANE:
        // Флаги/невидимый чекпоинт: плоскость без ограничений.
        return true;
    case GATE_MASK_ELLIPSE:
        return (u * u) / (half_w * half_w) + (w * w) / (half_h * half_h) <= 1.0f;
    case GATE_MASK_HEX: {
        // Правильный шестиугольник с плоским верхом: |w| ≤ hh в средней
        // половине ширины, дальше линейное сужение до 0 на |u| = hw.
        if (au > half_w) return false;
        const f32 flat = half_w * 0.5f;
        const f32 limit = (au <= flat)
            ? half_h
            : half_h * (half_w - au) / (half_w - flat);
        return aw <= limit;
    }
    case GATE_MASK_MULTI_RECT: {
        // Ladder/tower/double: три прямоугольных проёма столбиком.
        // A3-56: раскладка emit_gate_ladder симметрична Gate.p и строится из
        // тех же LADDER-формул (structures.h): шаг проёмов - от НОМИНАЛЬНОГО
        // полуразмера класса, хит-зона проёма - переданный half_h (запас на
        // винты GATE_PASS_DRONE_MARGIN уже добавлен в gate_pass_segment).
        // Перекладина геометрии занимает ровно промежуток между хит-зонами
        // соседних проёмов, поэтому маска и реальные проёмы совпадают.
        // A3-57: проёмов ровно три (центры k·step, k = −1..1). Верх рамы -
        // верх верхней перекладины 1.5·step + cross (cross = полувысота
        // перекладины из ladder_crossbar_half); выше неё проёма нет. Терм
        // |aw − 2·step| ≤ half_h принимал эту зону за «пятый» проём (A6-22-1).
        if (au > half_w) return false;
        const f32 nominal = half_h - GATE_PASS_DRONE_MARGIN;
        const f32 base = nominal > 0.0f ? nominal : half_h;
        const f32 step = ladder_pitch(base);
        const f32 cross = ladder_crossbar_half(base, GATE_PASS_DRONE_MARGIN);
        if (aw >= 1.5f * step + cross) return false;
        return aw <= half_h || std::fabs(aw - step) <= half_h;
    }
    case GATE_MASK_RECT:
    default:
        return au <= half_w && aw <= half_h;
    }
}

u8 gate_pass_segment(const Gate& g, const Vec3& from, const Vec3& to,
                     GatePassEvent& ev) {
    ev.gate = 0;
    ev.kind = GATE_PASS_NONE;
    ev.t = 0.0f;
    ev.hit = from;
    ev.u = 0.0f;
    ev.w = 0.0f;

    const Quat inv = q_conj(g.q);
    const Vec3 a = q_rotate(inv, v3_sub(from, g.p));
    const Vec3 b = q_rotate(inv, v3_sub(to, g.p));
    const f32 da = a.y, db = b.y;

    // Строгое пересечение: стороны должны быть по разные стороны плоскости.
    // da == 0 (спавн ровно на плоскости) входом не считается - ложного PASS
    // нет, знак инициализируется первым реальным положением.
    const bool fwd = da < 0.0f && db >= 0.0f;
    const bool bwd = da > 0.0f && db <= 0.0f;
    if (!fwd && !bwd) return GATE_PASS_NONE;

    const f32 denom = da - db;
    f32 t = (std::fabs(denom) > 1e-9f) ? da / denom : 0.0f;
    t = clampf(t, 0.0f, 1.0f);
    const Vec3 hit = v3_add(from, v3_scale(v3_sub(to, from), t));
    const Vec3 rel = q_rotate(inv, v3_sub(hit, g.p));

    const GateClassSpec spec = gate_class_spec(g.type);
    const f32 hw = spec.half_w + GATE_PASS_DRONE_MARGIN;
    const f32 hh = spec.half_h + GATE_PASS_DRONE_MARGIN;
    const bool inside = gate_aperture(spec.mask, rel.x, rel.z, hw, hh);

    ev.t = t;
    ev.hit = hit;
    ev.u = rel.x;
    ev.w = rel.z;
    ev.kind = inside ? (fwd ? GATE_PASS_FORWARD : GATE_PASS_BACKWARD)
                     : GATE_PASS_OUTSIDE;
    return ev.kind;
}

void gate_pass_init(GatePassTracker& t, u32 gate_count) {
    t.gate_count = gate_count < GATE_COUNT ? gate_count : GATE_COUNT;
    gate_pass_reset(t);
}

void gate_pass_reset(GatePassTracker& t) {
    t.next = 0;
    for (u32 i = 0; i < GATE_COUNT; ++i) t.cooldown[i] = 0.0f;
    t.prev = Vec3{0.0f, 0.0f, 0.0f};
    t.prev_valid = false;
}

u32 gate_pass_update(GatePassTracker& t, const Gate* gates, const Vec3& pos,
                     f32 dt_s, GatePassEvent* out, u32 max_out) {
    return gate_pass_scan(t, gates, pos, dt_s, out, max_out, false);
}

u32 gate_pass_update_all(GatePassTracker& t, const Gate* gates, const Vec3& pos,
                         f32 dt_s, GatePassEvent* out, u32 max_out) {
    return gate_pass_scan(t, gates, pos, dt_s, out, max_out, true);
}

} // namespace fs
