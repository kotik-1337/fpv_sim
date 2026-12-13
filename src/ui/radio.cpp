#include "ui/radio.h"
#include "config/drone_profile.h"
#include "config/radio_calibration.h"
#include "ui/calibration.h"
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Окна захвата мастера. Семпл подаётся раз в кадр UI (~60 Гц):
// центр ~1 с, диапазон ~4 с.
constexpr u32 RADIO_CENTER_SAMPLES = 64;
constexpr u32 RADIO_RANGE_SAMPLES  = 256;

// Размах оси, при котором полоса прогресса в шаге RANGE считается полной.
constexpr f32 RADIO_SPAN_TARGET = 700.0f;

// Предел deadband в UI (cal_validate допускает до 500).
constexpr f32 RADIO_DEADBAND_MAX = 200.0f;

struct RadioState {
    StickCalibration draft;     // черновик мастера
    RadioCalStep step;
    CalCapture cap;
    i16 live_min[CAL_AXES];      // живой размах текущего окна
    i16 live_max[CAL_AXES];
    f32 deadband;               // общий deadband-слайдер шага REVIEW
    char status[48];
};

RadioState g_radio;
bool g_radio_ready = false;

void ensure_init() {
    if (g_radio_ready) return;
    // Калибровка живёт в профиле (A2-15), здесь только состояние мастера.
    g_radio.draft = drone_profile_current().radio_cal;
    g_radio.step = RADIO_CAL_IDLE;
    g_radio.deadband = 0.0f;
    g_radio.status[0] = '\0';
    g_radio_ready = true;
}

void live_reset() {
    for (u32 a = 0; a < CAL_AXES; ++a) {
        g_radio.live_min[a] = CAL_RAW_LIMIT_HI;
        g_radio.live_max[a] = CAL_RAW_LIMIT_LO;
    }
}

void begin_capture(u32 window) {
    cal_capture_begin(g_radio.cap, window);
    live_reset();
}

void set_status(const char* s) {
    std::snprintf(g_radio.status, sizeof(g_radio.status), "%s", s ? s : "");
}

} // namespace

bool radio_cal_is_calibrated() {
    return drone_profile_current().radio_cal_valid;
}

const StickCalibration& radio_cal_current() {
    return drone_profile_current().radio_cal;
}

bool radio_cal_commit(const StickCalibration& cal) {
    if (!cal_validate(cal)) return false;
    // Сначала профиль файла: не записалось — гейт не открываем.
    if (!radio_cal_save(cal)) return false;
    DroneProfile prof = drone_profile_current();
    prof.radio_cal = cal;
    prof.radio_cal_valid = true;
    // A2-15: apply санитайзит калибровку и обновляет физику/FC профилем.
    // Побочный эффект: fc_set_pid переинициализирует PID (см. A2-10).
    drone_profile_apply(prof);
    return true;
}

void radio_cal_clear() {
    radio_cal_reset();   // удаляет ace_radio.cal
    DroneProfile prof = drone_profile_current();
    prof.radio_cal = cal_default();
    prof.radio_cal_valid = false;
    drone_profile_apply(prof);
}

void radio_cal_start() {
    ensure_init();
    g_radio.draft = radio_cal_current();
    g_radio.deadband = static_cast<f32>(g_radio.draft.deadband[0]);
    g_radio.step = RADIO_CAL_CENTER;
    begin_capture(RADIO_CENTER_SAMPLES);
    set_status("HOLD STICKS CENTER");
}

void radio_cal_cancel() {
    ensure_init();
    g_radio.step = RADIO_CAL_IDLE;
    set_status("CANCELED");
}

void radio_cal_feed(const StickSample& s) {
    ensure_init();
    if (g_radio.step != RADIO_CAL_CENTER && g_radio.step != RADIO_CAL_RANGE) return;
    if (cal_capture_full(g_radio.cap)) return;

    cal_capture_push(g_radio.cap, s);
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (s.ch[a] < g_radio.live_min[a]) g_radio.live_min[a] = s.ch[a];
        if (s.ch[a] > g_radio.live_max[a]) g_radio.live_max[a] = s.ch[a];
    }
    if (!cal_capture_full(g_radio.cap)) return;

    CalCaptureResult r;
    cal_capture_finish(g_radio.cap, r);
    if (g_radio.step == RADIO_CAL_CENTER) {
        // Центр не должен слипаться с краями: cal_validate требует строгий порядок.
        for (u32 a = 0; a < CAL_AXES; ++a) {
            i16 c = r.center[a];
            if (c < g_radio.draft.min[a] + 10) c = g_radio.draft.min[a] + 10;
            if (c > g_radio.draft.max[a] - 10) c = g_radio.draft.max[a] - 10;
            g_radio.draft.center[a] = c;
        }
        g_radio.step = RADIO_CAL_RANGE;
        begin_capture(RADIO_RANGE_SAMPLES);
        set_status("MOVE ALL STICKS");
        return;
    }

    if (!cal_capture_apply(g_radio.cap, g_radio.draft)) {
        // Ни одна ось не двигалась: окно заново, пользователь видит подсказку.
        begin_capture(RADIO_RANGE_SAMPLES);
        set_status("NO MOVEMENT - RETRY");
        return;
    }
    g_radio.step = RADIO_CAL_REVIEW;
    g_radio.deadband = static_cast<f32>(g_radio.draft.deadband[0]);
    set_status("CHECK AND SAVE");
}

RadioCalStep radio_cal_step() {
    ensure_init();
    return g_radio.step;
}

const char* radio_cal_status() {
    ensure_init();
    return g_radio.status;
}

f32 radio_cal_progress() {
    ensure_init();
    if (g_radio.cap.target == 0) return 0.0f;
    if (g_radio.cap.count >= g_radio.cap.target) return 1.0f;
    return static_cast<f32>(g_radio.cap.count) / static_cast<f32>(g_radio.cap.target);
}

f32 radio_cal_axis_progress(u32 axis) {
    ensure_init();
    if (axis >= CAL_AXES) return 0.0f;
    const i32 span = static_cast<i32>(g_radio.live_max[axis]) - g_radio.live_min[axis];
    if (span <= 0) return 0.0f;
    f32 t = static_cast<f32>(span) / RADIO_SPAN_TARGET;
    if (t > 1.0f) t = 1.0f;
    return t;
}

bool radio_cal_axis_moved(u32 axis) {
    ensure_init();
    if (axis >= CAL_AXES) return false;
    return static_cast<i32>(g_radio.live_max[axis]) - g_radio.live_min[axis] >= CAL_MOVE_MIN;
}

const StickCalibration& radio_cal_draft() {
    ensure_init();
    return g_radio.draft;
}

void radio_cal_set_deadband(f32 us) {
    ensure_init();
    if (us < 0.0f) us = 0.0f;
    if (us > RADIO_DEADBAND_MAX) us = RADIO_DEADBAND_MAX;
    g_radio.deadband = us;
    for (u32 a = 0; a < CAL_AXES; ++a) g_radio.draft.deadband[a] = static_cast<i16>(us + 0.5f);
}

f32 radio_cal_deadband() {
    ensure_init();
    return g_radio.deadband;
}

void radio_cal_set_invert(u32 axis, bool on) {
    ensure_init();
    if (axis >= CAL_AXES) return;
    const u8 bit = static_cast<u8>(1u << axis);
    if (on) g_radio.draft.reverse_mask = static_cast<u8>(g_radio.draft.reverse_mask | bit);
    else    g_radio.draft.reverse_mask = static_cast<u8>(g_radio.draft.reverse_mask & ~bit);
}

bool radio_cal_inverted(u32 axis) {
    ensure_init();
    if (axis >= CAL_AXES) return false;
    return ((g_radio.draft.reverse_mask >> axis) & 1u) != 0;
}

void radio_cal_draft_reset() {
    ensure_init();
    cal_reset(g_radio.draft);
    g_radio.deadband = 0.0f;
    set_status("DEFAULTS - NOT SAVED");
}

bool radio_cal_draft_commit() {
    ensure_init();
    if (!cal_validate(g_radio.draft)) {
        set_status("INVALID CAL");
        return false;
    }
    if (!radio_cal_commit(g_radio.draft)) {
        set_status("SAVE FAILED");
        return false;
    }
    g_radio.step = RADIO_CAL_IDLE;
    set_status("SAVED");
    return true;
}

} // namespace fs
