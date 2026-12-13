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

} // namespace

StickCalibration cal_default() {
    StickCalibration c{};
    c.version = CAL_VERSION;
    for (u32 a = 0; a < CAL_AXES; ++a) {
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
    // v[] не чистим: читаются только первые count отсчётов.
}

bool cal_capture_push(CalCapture& cap, const StickSample& s) {
    if (cap.count >= cap.target || cap.count >= CAL_CAPTURE_MAX) return false;
    for (u32 a = 0; a < CAL_AXES; ++a) {
        i16 v = s.ch[a];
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

bool cal_save(const StickCalibration& cal, u8* buf, u32 len) {
    if (!buf || len < CAL_BLOB_SIZE) return false;
    if (!cal_validate(cal)) return false;

    u32 o = 0;
    put_u16(buf + o, cal.version);
    o += 2;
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
    if (!buf || len < CAL_BLOB_SIZE) return false;

    StickCalibration t{};
    u32 o = 0;
    t.version = get_u16(buf + o);
    o += 2;
    if (t.version != CAL_VERSION) return false;   // чужая версия профиля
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
