#include "ui/calibration.h"

namespace fs {

namespace {

// Little-endian запись/чтение для blob'а профиля: формат не зависит от
// выравнивания и порядка байт хоста (WASM/Windows).
void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>(v >> 8);
}

u16 get_u16(const u8* p) {
    return static_cast<u16>(p[0] | (static_cast<u16>(p[1]) << 8));
}

void put_i16(u8* p, i16 v) { put_u16(p, static_cast<u16>(v)); }
i16  get_i16(const u8* p) { return static_cast<i16>(get_u16(p)); }

// Сортировка вставками: n <= CAL_CAPTURE_MAX, вызывается только на finish окна.
void sort_i16(i16* v, u32 n) {
    for (u32 i = 1; i < n; ++i) {
        const i16 x = v[i];
        u32 j = i;
        while (j > 0 && v[j - 1] > x) {
            v[j] = v[j - 1];
            --j;
        }
        v[j] = x;
    }
}

i32 abs_i32(i32 v) { return v < 0 ? -v : v; }

// Значение канала в допустимых границах raw.
i16 clamp_channel(i16 v) {
    if (v < CAL_RAW_LIMIT_LO) return CAL_RAW_LIMIT_LO;
    if (v > CAL_RAW_LIMIT_HI) return CAL_RAW_LIMIT_HI;
    return v;
}

} // namespace

StickCalibration cal_default() {
    StickCalibration c{};
    c.version = CAL_VERSION;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        c.source_ch[a] = static_cast<u8>(a);   // A5-32: AETR Mode 2
        c.min[a] = CAL_RAW_MIN;
        c.max[a] = CAL_RAW_MAX;
        c.center[a] = static_cast<i16>((CAL_RAW_MIN + CAL_RAW_MAX) / 2);
        c.trim[a] = 0;
        c.deadband[a] = 0;
        c.endpoint_lo[a] = CAL_RAW_MIN;
        c.endpoint_hi[a] = CAL_RAW_MAX;
    }
    c.reverse_mask = 0;
    return c;
}

void cal_reset(StickCalibration& cal) { cal = cal_default(); }

bool cal_validate(const StickCalibration& cal) {
    if (cal.version != CAL_VERSION) return false;
    // В Mode 2 всего 4 оси: старшие биты маски реверса должны быть нулевыми.
    if (cal.reverse_mask & 0xF0u) return false;
    // A5-32: source_ch - реальные каналы отчёта, без дублей (ось = канал).
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (cal.source_ch[a] >= CAL_CHANNELS) return false;
        for (u32 b = a + 1; b < CAL_AXES; ++b) {
            if (cal.source_ch[b] == cal.source_ch[a]) return false;
        }
    }
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (cal.min[a] < CAL_RAW_LIMIT_LO || cal.max[a] > CAL_RAW_LIMIT_HI) return false;
        if (!(cal.min[a] < cal.center[a] && cal.center[a] < cal.max[a])) return false;
        if (cal.endpoint_lo[a] < CAL_RAW_LIMIT_LO ||
            cal.endpoint_hi[a] > CAL_RAW_LIMIT_HI) return false;
        if (!(cal.endpoint_lo[a] < cal.center[a] &&
              cal.center[a] < cal.endpoint_hi[a])) return false;
        if (cal.trim[a] < -400 || cal.trim[a] > 400) return false;
        if (cal.deadband[a] < 0 || cal.deadband[a] > 500) return false;
    }
    return true;
}

bool cal_can_save(const StickCalibration& cal) {
    if (!cal_validate(cal)) return false;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        // A5-35: неполный ход допустим, вырожденный/шумовой - нет.
        const i32 span = static_cast<i32>(cal.endpoint_hi[a]) - cal.endpoint_lo[a];
        if (span < CAL_AXIS_MIN_VALID_SPAN) return false;
    }
    return true;
}

f32 cal_apply_axis(const StickCalibration& cal, u32 axis, f32 raw) {
    if (axis >= CAL_AXES) return 0.0f;
    if (raw != raw) return 0.0f;   // NaN → нейтраль
    // Inf и абсурдно большие значения зажимаем до безопасной арифметики.
    if (raw < -1e6f) raw = -1e6f;
    if (raw > 1e6f) raw = 1e6f;

    const f32 lo = static_cast<f32>(cal.endpoint_lo[axis]);
    const f32 hi = static_cast<f32>(cal.endpoint_hi[axis]);
    if (!(hi - lo >= 100.0f)) return 0.0f;   // битые endpoints → нейтраль

    const bool rev = ((cal.reverse_mask >> axis) & 1u) != 0;

    if (axis == CAL_THROTTLE) {
        // Газ: [lo + trim, hi] → [0,1]; trim сдвигает idle.
        f32 tlo = lo + static_cast<f32>(cal.trim[axis]);
        if (tlo > hi - 100.0f) tlo = hi - 100.0f;
        const f32 span = hi - tlo;
        f32 t = (raw - tlo) / span;
        if (!(t > 0.0f)) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        if (rev) t = 1.0f - t;
        // Deadband гасит низ выхода (idle) уже после reverse, с рескейлом.
        f32 db = static_cast<f32>(cal.deadband[axis]) / span;
        if (db < 0.0f) db = 0.0f;
        if (db > 0.9f) db = 0.9f;
        if (t < db) return 0.0f;
        return (t - db) / (1.0f - db);
    }

    // Центрированные оси: центр с trim, зажатый в endpoints.
    f32 ctr = static_cast<f32>(cal.center[axis]) + static_cast<f32>(cal.trim[axis]);
    if (ctr < lo + 1.0f) ctr = lo + 1.0f;
    if (ctr > hi - 1.0f) ctr = hi - 1.0f;

    // Мёртвая зона вокруг центра, не больше половины меньшей стороны.
    f32 db = static_cast<f32>(cal.deadband[axis]);
    if (db < 0.0f) db = 0.0f;
    const f32 room = (hi - ctr < ctr - lo) ? (hi - ctr) : (ctr - lo);
    if (db > room - 1.0f) db = room - 1.0f;
    if (db < 0.0f) db = 0.0f;

    f32 d = raw - ctr;
    if (d > db) d -= db;
    else if (d < -db) d += db;
    else d = 0.0f;

    const f32 pos = hi - ctr - db;
    const f32 neg = ctr - lo - db;
    f32 out = 0.0f;
    if (d > 0.0f && pos > 0.0f) out = d / pos;
    else if (d < 0.0f && neg > 0.0f) out = d / neg;
    if (out > 1.0f) out = 1.0f;
    if (out < -1.0f) out = -1.0f;
    if (rev) out = -out;
    return out;
}

void cal_apply_raw(const StickCalibration& cal, const i16 raw[CAL_AXES], f32 out[CAL_AXES]) {
    for (u32 a = 0; a < CAL_AXES; ++a) out[a] = cal_apply_axis(cal, a, static_cast<f32>(raw[a]));
}

void cal_apply(const StickCalibration& cal, const StickSample& s, f32 out[CAL_AXES]) {
    for (u32 a = 0; a < CAL_AXES; ++a) out[a] = cal_apply_axis(cal, a, static_cast<f32>(s.ch[a]));
}

void cal_capture_begin(CalCapture& cap, u32 window) {
    if (window < 16) window = 16;
    if (window > CAL_CAPTURE_MAX) window = CAL_CAPTURE_MAX;
    cap.target = window;
    cap.count = 0;
    cap.ignore_mask = 0;
    // v[] не чистим: читаются только первые count отсчётов.
}

void cal_capture_ignore(CalCapture& cap, u8 mask) { cap.ignore_mask = mask; }

bool cal_capture_push(CalCapture& cap, const StickSample& s) {
    if (cap.count >= cap.target || cap.count >= CAL_CAPTURE_MAX) return false;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        // A5-26: ось-тумблер пишется нейтралью: не «двигается» и не попадает
        // в cal_capture_apply, даже если пользователь щёлкает тумблером.
        i16 v = ((cap.ignore_mask >> a) & 1u) ? static_cast<i16>(1500) : s.ch[a];
        if (v < CAL_RAW_LIMIT_LO) v = CAL_RAW_LIMIT_LO;
        if (v > CAL_RAW_LIMIT_HI) v = CAL_RAW_LIMIT_HI;
        cap.v[a][cap.count] = v;
    }
    ++cap.count;
    return true;
}

bool cal_capture_full(const CalCapture& cap) {
    return cap.target > 0 && cap.count >= cap.target;
}

bool cal_capture_finish(const CalCapture& cap, CalCaptureResult& out) {
    out.moved_mask = 0;
    out.complete = false;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        out.min[a] = 0;
        out.max[a] = 0;
        out.center[a] = 0;
    }
    if (cap.count == 0 || cap.target == 0) return false;
    out.complete = cap.count >= cap.target;

    i16 buf[CAL_CAPTURE_MAX];
    for (u32 a = 0; a < CAL_AXES; ++a) {
        const u32 n = cap.count;
        for (u32 i = 0; i < n; ++i) buf[i] = cap.v[a][i];
        sort_i16(buf, n);

        // Робастные min/max: отбрасываем по 5% крайних отсчётов,
        // одиночный выброс (спайк) не попадает в результат.
        const u32 trim = n * CAL_TRIM_PERCENT / 100u;
        const i16 mn = buf[trim];
        const i16 mx = buf[n - 1 - trim];
        out.min[a] = mn;
        out.max[a] = mx;
        if (mx - mn >= CAL_MOVE_MIN) {
            out.moved_mask = static_cast<u8>(out.moved_mask | (1u << a));
        }

        // Центр: медиана; у газа (не пружинный) — середина диапазона.
        i16 ctr = buf[n / 2];
        if (a == CAL_THROTTLE || ctr <= mn || ctr >= mx) {
            ctr = static_cast<i16>((static_cast<i32>(mn) + mx) / 2);
        }
        out.center[a] = ctr;
    }
    return out.complete;
}

bool cal_capture_apply(const CalCapture& cap, StickCalibration& cal) {
    CalCaptureResult r;
    if (!cal_capture_finish(cap, r)) return false;
    u32 applied = 0;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (!(r.moved_mask & (1u << a))) continue;
        cal.min[a] = r.min[a];
        cal.max[a] = r.max[a];
        cal.center[a] = r.center[a];
        cal.endpoint_lo[a] = r.min[a];
        cal.endpoint_hi[a] = r.max[a];
        ++applied;
    }
    return applied != 0;
}

// ── A5-26: классификация каналов (A5-35: 16 каналов, маски u16) ────────

namespace {

// Процентиль по гистограмме шага: точность - половина бина.
i16 hist_percentile(const u16* h, u32 total, u32 pct) {
    if (total == 0) return 0;
    const u32 target = total * pct / 100u;
    u32 acc = 0;
    for (u32 b = 0; b < CAL_HIST_BINS; ++b) {
        acc += h[b];
        if (acc > target) {
            return static_cast<i16>(CAL_RAW_LIMIT_LO +
                                    static_cast<i32>(b) * CAL_HIST_BIN +
                                    CAL_HIST_BIN / 2);
        }
    }
    return CAL_RAW_LIMIT_HI;
}

u32 hist_bin(i16 v) {
    const i32 b = (static_cast<i32>(v) - CAL_RAW_LIMIT_LO) / CAL_HIST_BIN;
    if (b < 0) return 0;
    if (b >= static_cast<i32>(CAL_HIST_BINS)) return CAL_HIST_BINS - 1;
    return static_cast<u32>(b);
}

u32 popcount64(u64 v) {
    u32 n = 0;
    while (v) {
        v &= v - 1;
        ++n;
    }
    return n;
}

// Ход заполнен непрерывно (стик/пот), а не двумя-тремя позициями (тумблер).
bool watch_wide(const CalChannelWatch& w) {
    const i32 span = static_cast<i32>(w.hi) - w.lo;
    if (span <= 0) return false;
    const u32 bins = static_cast<u32>(span / CAL_COVER_BIN) + 1;
    return popcount64(w.cover) * 100u >= bins * CAL_COVER_PROP_PCT;
}

} // namespace

void cal_watch_reset(CalChannelWatch& w) {
    w.lo = CAL_RAW_LIMIT_HI;
    w.hi = CAL_RAW_LIMIT_LO;
    w.last = 0;
    w.count = 0;
    w.cover = 0;
    w.level_count = 0;
    w.positions = 0;
    w.cand = 0;
    w.cand_count = 0;
    w.is_switch = false;
    w.is_prop = false;
    for (u32 i = 0; i < CAL_LEVEL_MAX; ++i) {
        w.level[i] = 0;
        w.weight[i] = 0;
    }
}

void cal_watch_push(CalChannelWatch& w, i16 v) {
    ++w.count;
    w.last = v;
    if (w.level_count == 0) {
        w.lo = v;
        w.hi = v;
        const i32 cb = (static_cast<i32>(v) - CAL_RAW_LIMIT_LO) / CAL_COVER_BIN;
        if (cb >= 0 && cb < 64) w.cover |= (1ull << cb);
        w.level[0] = v;
        w.weight[0] = 1;
        w.level_count = 1;
        w.positions = 1;   // первая позиция
        w.cand = v;
        w.cand_count = 1;
        return;
    }
    if (v < w.lo) w.lo = v;
    if (v > w.hi) w.hi = v;
    const i32 cb = (static_cast<i32>(v) - CAL_RAW_LIMIT_LO) / CAL_COVER_BIN;
    if (cb >= 0 && cb < 64) w.cover |= (1ull << cb);

    // Принадлежит ли значение уже известному кластеру?
    u32 known = CAL_LEVEL_MAX;
    for (u32 i = 0; i < w.level_count; ++i) {
        if (abs_i32(static_cast<i32>(v) - w.level[i]) <= CAL_LEVEL_TOL) {
            known = i;
            break;
        }
    }
    if (known < CAL_LEVEL_MAX) {
        ++w.weight[known];
        w.cand_count = 0;
    } else {
        // Новый кластер подтверждается CAL_LEVEL_CONFIRM семплами подряд:
        // одиночный шум не превращает стик в тумблер.
        if (w.cand_count == 0 || abs_i32(static_cast<i32>(v) - w.cand) > CAL_LEVEL_TOL) {
            w.cand = v;
            w.cand_count = 1;
        } else if (w.cand_count < 255) {
            ++w.cand_count;
        }
        if (w.cand_count >= CAL_LEVEL_CONFIRM) {
            if (w.level_count < CAL_LEVEL_MAX) {
                // Позиция - кластер, далёкий от всех прежних. Плавный ход
                // стика даёт близкие кластеры и позицию не растит.
                i32 nearest = 0x7FFFFFFF;
                for (u32 i = 0; i < w.level_count; ++i) {
                    const i32 dist = abs_i32(static_cast<i32>(w.cand) - w.level[i]);
                    if (dist < nearest) nearest = dist;
                }
                if (nearest >= CAL_SWITCH_SPAN) ++w.positions;
                w.weight[w.level_count] = w.cand_count;
                w.level[w.level_count++] = w.cand;
            } else {
                w.is_prop = true;   // кластеров больше, чем у тумблера
            }
            w.cand_count = 0;
        }
    }

    // Решение sticky: один раз дискретный - навсегда (гистерезис).
    // Непрерывный ход (высокое покрытие) тумблером не считается.
    if (!w.is_switch && !w.is_prop && w.positions >= 2 && !watch_wide(w)) w.is_switch = true;
}

CalChannelKind cal_watch_kind(const CalChannelWatch& w) {
    if (w.level_count == 0 || w.count == 0) return CAL_CH_NONE;
    const i32 span = static_cast<i32>(w.hi) - w.lo;
    if (span < CAL_MOVE_MIN) return CAL_CH_STATIC;
    if (watch_wide(w)) return CAL_CH_PROPORTIONAL;
    if (w.positions < 2) return CAL_CH_PROPORTIONAL;
    if (w.level_count == 2) {
        // Momentary: один кластер доминирует по времени, второй - короткий выброс.
        const u32 major = w.weight[0] > w.weight[1] ? w.weight[0] : w.weight[1];
        if (static_cast<u64>(major) * 5 >= static_cast<u64>(w.count) * 4) return CAL_CH_MOMENTARY;
        return CAL_CH_2POS;
    }
    if (w.level_count == 3) {
        i16 lv[3] = {w.level[0], w.level[1], w.level[2]};
        sort_i16(lv, 3);
        const i32 tol = (static_cast<i32>(lv[2]) - lv[0]) / 10;
        const i32 mid = (static_cast<i32>(lv[0]) + lv[2]) / 2;
        if (abs_i32(static_cast<i32>(lv[1]) - mid) <= tol) return CAL_CH_3POS;
        return CAL_CH_NPOS;
    }
    return CAL_CH_NPOS;   // 4..8 кластеров
}

i16 cal_aux_baseline(const CalChannelWatch& w) {
    if (w.level_count == 0) return 0;
    u32 best = 0;
    for (u32 i = 1; i < w.level_count; ++i) {
        if (w.weight[i] > w.weight[best]) best = i;
    }
    return w.level[best];
}

bool cal_aux_active(const CalChannelWatch& w, i16 v) {
    if (w.level_count == 0) return false;
    // «Нажато» = отклонение от покоя в любую сторону, а не абсолютное 1000/2000.
    return abs_i32(static_cast<i32>(v) - cal_aux_baseline(w)) > CAL_LEVEL_TOL;
}

i32 cal_aux_position(const CalChannelWatch& w, i16 v) {
    const CalChannelKind k = cal_watch_kind(w);
    if (k != CAL_CH_2POS && k != CAL_CH_3POS && k != CAL_CH_MOMENTARY && k != CAL_CH_NPOS) {
        return -1;
    }
    i16 lv[CAL_LEVEL_MAX];
    for (u32 i = 0; i < w.level_count; ++i) lv[i] = w.level[i];
    sort_i16(lv, w.level_count);
    u32 best = 0;
    for (u32 i = 1; i < w.level_count; ++i) {
        const i32 d1 = abs_i32(static_cast<i32>(v) - lv[i]);
        const i32 d0 = abs_i32(static_cast<i32>(v) - lv[best]);
        if (d1 < d0) best = i;
    }
    return static_cast<i32>(best);
}

// ── A5-26: полный диапазон по всем каналам (первый шаг мастера) ────────

void cal_range_begin(CalRange& r) {
    r.count = 0;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        cal_watch_reset(r.watch[c]);
        for (u32 b = 0; b < CAL_HIST_BINS; ++b) r.hist[c][b] = 0;
    }
}

bool cal_range_push(CalRange& r, const i16 channels[CAL_CHANNELS]) {
    if (!channels) return false;
    ++r.count;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        const i16 v = clamp_channel(channels[c]);
        ++r.hist[c][hist_bin(v)];
        cal_watch_push(r.watch[c], v);
    }
    return true;   // окно не ограничено: конца по семплам нет
}

bool cal_range_push(CalRange& r, const StickSample& s) {
    return cal_range_push(r, s.ch);
}

void cal_range_finish(const CalRange& r, CalRangeResult& out) {
    out.switch_mask = 0;
    out.moved_mask = 0;
    out.moved_count = 0;
    out.candidate_mask = 0;
    out.candidate_count = 0;
    out.complete = false;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        out.min[c] = 1500;
        out.max[c] = 1500;
        out.center[c] = 1500;
        out.travel[c] = 0;
    }
    if (r.count == 0) return;   // данных нет: нейтраль, масок нет

    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        // A5-35: возвращаем фактические края и центр и для неполного хода.
        out.min[c] = hist_percentile(r.hist[c], r.count, 5);
        out.max[c] = hist_percentile(r.hist[c], r.count, 95);
        out.center[c] = hist_percentile(r.hist[c], r.count, 50);
        out.travel[c] = static_cast<i16>(static_cast<i32>(out.max[c]) - out.min[c]);
        if (r.watch[c].is_switch) out.switch_mask = static_cast<u16>(out.switch_mask | (1u << c));
        if (!((out.switch_mask >> c) & 1u) &&
            static_cast<i32>(out.max[c]) - out.min[c] >= CAL_AXIS_MIN_VALID_SPAN) {
            out.moved_mask = static_cast<u16>(out.moved_mask | (1u << c));
            ++out.moved_count;
        }
        // Кандидаты в оси: только плавно двигавшиеся каналы; кнопки/тумблеры
        // и статик/шум исключены классификатором канала.
        if (!((out.switch_mask >> c) & 1u) && !r.watch[c].is_switch &&
            cal_watch_kind(r.watch[c]) == CAL_CH_PROPORTIONAL) {
            out.candidate_mask = static_cast<u16>(out.candidate_mask | (1u << c));
            ++out.candidate_count;
        }
    }
    out.complete = out.moved_count >= CAL_AXES;
}

// ── A5-26: захват центра без таймаута ──────────────────────────────────

void cal_center_begin(CalCenter& c, u32 hold) {
    if (hold < 2) hold = 2;
    if (hold > 600) hold = 600;
    c.hold = hold;
    c.count = 0;
    c.win_count = 0;
    c.win_pos = 0;
    c.ignore_mask = 0;
    c.done = false;
    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) {
        cal_watch_reset(c.watch[ch]);
        c.med[ch] = 0;
        c.run_med[ch] = 0;
        c.stable[ch] = 0;
        for (u32 i = 0; i < CAL_CENTER_WIN; ++i) c.win[ch][i] = 0;
    }
}

void cal_center_ignore(CalCenter& c, u16 channel_mask) { c.ignore_mask = channel_mask; }

bool cal_center_push(CalCenter& c, const StickSample& s) {
    if (c.done) return false;
    ++c.count;
    if (c.win_count < CAL_CENTER_WIN) ++c.win_count;
    const u32 pos = c.win_pos;
    c.win_pos = (c.win_pos + 1) % CAL_CENTER_WIN;

    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) {
        const i16 v = clamp_channel(s.ch[ch]);
        c.win[ch][pos] = v;
        cal_watch_push(c.watch[ch], v);

        // Медиана окна - устойчивый центр: короткий спайк её не сдвигает.
        i16 buf[CAL_CENTER_WIN];
        const u32 n = c.win_count;
        for (u32 i = 0; i < n; ++i) buf[i] = c.win[ch][i];
        sort_i16(buf, n);
        c.med[ch] = buf[n / 2];

        // Серия: значение в допуске от медианы И медиана не уехала от опоры
        // серии. Первое ловит шум/дребезг/спайк, второе - дрейф, который
        // маскируется запаздыванием медианы.
        const i32 dmed = abs_i32(static_cast<i32>(v) - c.med[ch]);
        if (c.stable[ch] == 0) {
            c.run_med[ch] = c.med[ch];
            c.stable[ch] = 1;
        } else if (dmed > CAL_CENTER_TOL ||
                   abs_i32(static_cast<i32>(c.med[ch]) - c.run_med[ch]) > CAL_CENTER_TOL) {
            c.run_med[ch] = c.med[ch];
            c.stable[ch] = 1;
        } else if (c.stable[ch] < c.hold) {
            ++c.stable[ch];
        }
    }

    // Готовность: все профильные каналы устоялись. Тумблеры и ignore не мешают.
    bool done = true;
    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) {
        if (c.watch[ch].is_switch) continue;
        if ((c.ignore_mask >> ch) & 1u) continue;
        if (c.stable[ch] < c.hold) {
            done = false;
            break;
        }
    }
    c.done = done;
    return true;
}

bool cal_center_done(const CalCenter& c) { return c.done; }

f32 cal_center_progress(const CalCenter& c) {
    if (c.hold == 0) return 0.0f;
    f32 p = 1.0f;
    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) {
        if (c.watch[ch].is_switch) continue;
        if ((c.ignore_mask >> ch) & 1u) continue;
        const u32 st = c.stable[ch] < c.hold ? c.stable[ch] : c.hold;
        const f32 t = static_cast<f32>(st) / static_cast<f32>(c.hold);
        if (t < p) p = t;
    }
    return p;
}

u16 cal_center_switch_mask(const CalCenter& c) {
    u16 m = 0;
    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) {
        if (c.watch[ch].is_switch) m = static_cast<u16>(m | (1u << ch));
    }
    return m;
}

u16 cal_center_prop_mask(const CalCenter& c) {
    return static_cast<u16>(~(cal_center_switch_mask(c) | c.ignore_mask));
}

bool cal_center_finish(const CalCenter& c, CalCenterResult& out) {
    out.done = c.done;
    out.switch_mask = cal_center_switch_mask(c);
    out.ignore_mask = c.ignore_mask;
    out.prop_mask = static_cast<u16>(~(out.switch_mask | out.ignore_mask));
    for (u32 ch = 0; ch < CAL_CHANNELS; ++ch) out.center[ch] = c.med[ch];
    return out.done;
}

// ── A5-26: пошаговый автодетект осей ───────────────────────────────────

void cal_detect_reset(CalDetect& d) {
    d.session = false;
    d.axis = 0;
    d.count = 0;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        d.baseline[c] = 0;
        d.move_cnt[c] = 0;
        d.rest_sum[c] = 0;
        d.rest_n[c] = 0;
        d.noise[c] = 0;
        cal_watch_reset(d.watch[c]);
        for (u32 b = 0; b < CAL_HIST_BINS; ++b) d.hist[c][b] = 0;
    }
    d.switch_mask = 0;
    d.candidate_mask = 0;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        d.assigned[a] = 0;
        d.assigned_rest[a] = 0;
        d.assigned_p5[a] = 0;
        d.assigned_p95[a] = 0;
        d.assigned_noise[a] = 0;
    }
    d.assigned_inv = 0;
    d.solved_mask = 0;
}

void cal_detect_ignore_switches(CalDetect& d, u16 switch_mask) { d.switch_mask = switch_mask; }

void cal_detect_set_candidates(CalDetect& d, u16 candidate_mask) {
    d.candidate_mask = candidate_mask;
}

void cal_detect_begin(CalDetect& d, u32 axis, const i16 baseline[CAL_CHANNELS]) {
    if (!d.session) {
        // Маски, заданные до первого шага, сохраняем.
        const u16 mask = d.switch_mask;
        const u16 cand = d.candidate_mask;
        cal_detect_reset(d);
        d.switch_mask = mask;
        d.candidate_mask = cand;
        d.session = true;
    }
    d.axis = axis;
    d.count = 0;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        d.baseline[c] = clamp_channel(baseline ? baseline[c] : static_cast<i16>(1500));
        d.move_cnt[c] = 0;
        d.rest_sum[c] = 0;
        d.rest_n[c] = 0;
        d.noise[c] = 0;
        cal_watch_reset(d.watch[c]);
        for (u32 b = 0; b < CAL_HIST_BINS; ++b) d.hist[c][b] = 0;
    }
}

bool cal_detect_push(CalDetect& d, const i16 channels[CAL_CHANNELS]) {
    if (!d.session || !channels) return false;
    ++d.count;   // окно не ограничено: этап завершает пользователь (Enter)
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        const i16 v = clamp_channel(channels[c]);
        ++d.hist[c][hist_bin(v)];
        cal_watch_push(d.watch[c], v);
        const i32 delta = static_cast<i32>(v) - d.baseline[c];
        const i32 adelta = abs_i32(delta);
        if (adelta > CAL_MOVE_MIN) {
            ++d.move_cnt[c];
        } else {
            // Покой: среднее для центра и разброс для deadband.
            d.rest_sum[c] += v;
            ++d.rest_n[c];
            if (adelta > d.noise[c]) d.noise[c] = static_cast<i16>(adelta);
        }
    }
    return true;
}

bool cal_detect_push(CalDetect& d, const StickSample& s) {
    return cal_detect_push(d, s.ch);
}

CalDetectResult cal_detect_result(const CalDetect& d) {
    CalDetectResult r{};
    r.status = CAL_DETECT_NONE;
    r.axis = d.axis;
    r.channel = 0xFF;
    r.inverted = false;
    r.travel = 0;
    r.rival = 0xFF;
    r.rival_travel = 0;
    r.conflict_axis = 0xFFFFFFFFu;
    if (!d.session || d.count == 0 || d.axis >= CAL_AXES) return r;

    // Ход канала = p95 - p5: робастная амплитуда, спайк её не расширяет.
    i32 travel[CAL_CHANNELS];
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        travel[c] = 0;
        if ((d.switch_mask >> c) & 1u) continue;   // тумблер/кнопка - не ось
        if (d.watch[c].is_switch) continue;
        // A5-35: ось берём только из пропорциональных кандидатов шага RANGE.
        if (d.candidate_mask != 0 && !((d.candidate_mask >> c) & 1u)) continue;
        if (d.move_cnt[c] < CAL_DETECT_HOLD) continue;
        const i32 p5 = hist_percentile(d.hist[c], d.count, 5);
        const i32 p95 = hist_percentile(d.hist[c], d.count, 95);
        if (p95 - p5 >= CAL_AXIS_MIN_VALID_SPAN) travel[c] = p95 - p5;
    }

    u32 best = 0;
    for (u32 c = 1; c < CAL_CHANNELS; ++c) {
        if (travel[c] > travel[best]) best = c;
    }
    if (travel[best] == 0) {
        r.status = CAL_DETECT_RETRY;   // движения нет - повтори шаг
        return r;
    }

    r.channel = static_cast<u8>(best);
    r.travel = static_cast<i16>(travel[best]);

    // Инверсия: доминирующее отклонение от покоя с запасом на шум бинов.
    // При симметричном ходе знак неопределён - остаётся false, правится в REVIEW.
    const i32 p5 = hist_percentile(d.hist[best], d.count, 5);
    const i32 p95 = hist_percentile(d.hist[best], d.count, 95);
    const i32 down = static_cast<i32>(d.baseline[best]) - p5;
    const i32 up = p95 - d.baseline[best];
    r.inverted = down > up + CAL_CENTER_TOL;

    // Второй претендент: лучший должен быть минимум вдвое больше.
    u32 rival = 0xFF;
    for (u32 c = 0; c < CAL_CHANNELS; ++c) {
        if (c == best || travel[c] == 0) continue;
        if (rival == 0xFF || travel[c] > travel[rival]) rival = c;
    }
    r.status = CAL_DETECT_FOUND;
    if (rival != 0xFF) {
        r.rival = static_cast<u8>(rival);
        r.rival_travel = static_cast<i16>(travel[rival]);
        if (travel[best] < travel[rival] * 2) r.status = CAL_DETECT_CONFLICT;
    }

    // Один канал на две оси: проверяем прошлые назначения.
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (a == d.axis) continue;
        if (d.assigned[a] == best + 1) {
            r.status = CAL_DETECT_CONFLICT;
            r.conflict_axis = a;
        }
    }
    return r;
}

bool cal_detect_commit(CalDetect& d, bool confirm) {
    const CalDetectResult r = cal_detect_result(d);
    if (r.status != CAL_DETECT_FOUND && r.status != CAL_DETECT_CONFLICT) return false;
    if (r.status == CAL_DETECT_CONFLICT && !confirm) return false;   // нужно подтверждение
    if (r.axis >= CAL_AXES || r.channel >= CAL_CHANNELS) return false;
    if (d.assigned[r.axis] != 0 && d.assigned[r.axis] != r.channel + 1 && !confirm) return false;

    d.assigned[r.axis] = static_cast<u8>(r.channel + 1);
    if (r.inverted) d.assigned_inv = static_cast<u8>(d.assigned_inv | (1u << r.axis));
    else            d.assigned_inv = static_cast<u8>(d.assigned_inv & ~(1u << r.axis));
    // Центр - среднее значений покоя (не один шумный семпл baseline).
    d.assigned_rest[r.axis] = d.rest_n[r.channel] != 0
        ? static_cast<i16>(d.rest_sum[r.channel] / static_cast<i32>(d.rest_n[r.channel]))
        : d.baseline[r.channel];
    d.assigned_p5[r.axis] = hist_percentile(d.hist[r.channel], d.count, 5);
    d.assigned_p95[r.axis] = hist_percentile(d.hist[r.channel], d.count, 95);
    d.assigned_noise[r.axis] = d.noise[r.channel];
    d.solved_mask = static_cast<u8>(d.solved_mask | (1u << r.axis));
    return true;
}

bool cal_detect_fill(const CalDetect& d, const CalRangeResult& range,
                     StickCalibration& cal) {
    // Частичный результат не применяется: все четыре оси должны быть найдены.
    if (d.solved_mask != 0x0F) return false;
    StickCalibration t = cal;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        const u32 slot = d.assigned[a];
        if (slot == 0 || slot > CAL_CHANNELS) return false;
        const u32 ch = slot - 1;

        // A5-35: крайние точки - фактические min/max шага RANGE, объединённые
        // с краями направленного шага оси. Полнота хода не требуется:
        // принимаем и неполный ход (1200..1800), отвергаем только шум/вырождение.
        i16 lo = range.min[ch];
        i16 hi = range.max[ch];
        if (d.assigned_p5[a] < lo) lo = d.assigned_p5[a];
        if (d.assigned_p95[a] > hi) hi = d.assigned_p95[a];
        if (static_cast<i32>(hi) - lo < CAL_AXIS_MIN_VALID_SPAN) return false;

        t.min[a] = lo;
        t.max[a] = hi;
        t.endpoint_lo[a] = lo;
        t.endpoint_hi[a] = hi;
        t.source_ch[a] = static_cast<u8>(ch);   // A5-32: ось -> канал отчёта

        // Центр не слипается с краем (A7-12 E15): отступ - четверть хода.
        i16 margin = static_cast<i16>((static_cast<i32>(hi) - lo) / 4);
        if (margin < 1) margin = 1;
        i16 ctr = d.assigned_rest[a];
        if (ctr < lo + margin) ctr = static_cast<i16>(lo + margin);
        if (ctr > hi - margin) ctr = static_cast<i16>(hi - margin);
        t.center[a] = ctr;

        // Deadband от шума покоя: 3*шум, но не меньше 5 и не больше 100 us.
        i32 db = static_cast<i32>(d.assigned_noise[a]) * 3;
        if (db < 5) db = 5;
        if (db > 100) db = 100;
        t.deadband[a] = static_cast<i16>(db);

        if (a == CAL_THROTTLE) {
            // Газ не центрируется: центр посередине только ради cal_validate,
            // idle = endpoint_lo (+ trim), при инверсии - верхний край.
            t.center[a] = static_cast<i16>((static_cast<i32>(lo) + hi) / 2);
        }
        if (d.assigned_inv & (1u << a)) {
            t.reverse_mask = static_cast<u8>(t.reverse_mask | (1u << a));
        } else {
            t.reverse_mask = static_cast<u8>(t.reverse_mask & ~(1u << a));
        }
    }
    // cal_can_save включает cal_validate и проверку невырожденности каждой оси.
    if (!cal_can_save(t)) return false;
    cal = t;
    return true;
}

bool cal_capture_apply_complete(const CalCapture& cap, StickCalibration& cal) {
    CalCaptureResult r;
    if (!cal_capture_finish(cap, r)) return false;
    // Частичный захват не применяется (A7-12 F06): каждая не игнорируемая
    // ось должна быть реально пройдена, иначе результат неполный.
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if ((cap.ignore_mask >> a) & 1u) continue;
        if (!(r.moved_mask & (1u << a))) return false;
    }
    u32 applied = 0;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if ((cap.ignore_mask >> a) & 1u) continue;
        cal.min[a] = r.min[a];
        cal.max[a] = r.max[a];
        cal.center[a] = r.center[a];
        cal.endpoint_lo[a] = r.min[a];
        cal.endpoint_hi[a] = r.max[a];
        ++applied;
    }
    return applied != 0;
}

bool cal_save(const StickCalibration& cal, u8* buf, u32 len) {
    if (!buf || len < CAL_BLOB_SIZE) return false;
    if (!cal_validate(cal)) return false;

    u32 o = 0;
    put_u16(buf + o, cal.version);
    o += 2;
    // A5-32: раскладка канал -> ось идёт сразу после версии.
    for (u32 a = 0; a < CAL_AXES; ++a) buf[o++] = cal.source_ch[a];
    const i16* fields[7] = {cal.min, cal.max, cal.center, cal.trim,
                            cal.deadband, cal.endpoint_lo, cal.endpoint_hi};
    for (u32 f = 0; f < 7; ++f) {
        for (u32 a = 0; a < CAL_AXES; ++a) {
            put_i16(buf + o, fields[f][a]);
            o += 2;
        }
    }
    buf[o] = cal.reverse_mask;
    return true;
}

bool cal_load(StickCalibration& cal, const u8* buf, u32 len) {
    if (!buf || len < 2) return false;

    StickCalibration t{};
    u32 o = 0;
    t.version = get_u16(buf + o);
    o += 2;
    if (t.version == 1) {
        // Миграция v1 -> v2: старый профиль без source_ch = тождественный
        // AETR-порядок 0..3 (A5-30/A5-32).
        if (len < CAL_BLOB_SIZE_V1) return false;
        for (u32 a = 0; a < CAL_AXES; ++a) t.source_ch[a] = static_cast<u8>(a);
        t.version = CAL_VERSION;
    } else if (t.version == CAL_VERSION) {
        if (len < CAL_BLOB_SIZE) return false;
        for (u32 a = 0; a < CAL_AXES; ++a) t.source_ch[a] = buf[o++];
    } else {
        return false;   // чужая версия профиля
    }
    i16* fields[7] = {t.min, t.max, t.center, t.trim,
                      t.deadband, t.endpoint_lo, t.endpoint_hi};
    for (u32 f = 0; f < 7; ++f) {
        for (u32 a = 0; a < CAL_AXES; ++a) {
            fields[f][a] = get_i16(buf + o);
            o += 2;
        }
    }
    t.reverse_mask = buf[o];
    if (!cal_validate(t)) return false;   // мусор в буфере не применяем
    cal = t;
    return true;
}

} // namespace fs
