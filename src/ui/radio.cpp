#include "ui/radio.h"
#include "config/drone_profile.h"
#include "config/radio_calibration.h"
#include "ui/calibration.h"
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Окно захвата диапазона. Семпл подаётся раз в кадр UI (~60 Гц), ~4 с.
// Центр захватывается по устойчивости (A5-26), без таймаута.
constexpr u32 RADIO_RANGE_SAMPLES  = 256;

// Размах оси, при котором полоса прогресса в шаге RANGE считается полной.
constexpr f32 RADIO_SPAN_TARGET = 700.0f;

// Предел deadband в UI (cal_validate допускает до 500).
constexpr f32 RADIO_DEADBAND_MAX = 200.0f;

struct RadioState {
    StickCalibration draft;     // черновик мастера
    RadioCalStep step;
    CalCenter center;           // A5-26: устойчивый захват центра
    CalCapture cap;
    u8  switch_mask;            // каналы-тумблеры (не оси)
    u8  shown_switches;         // что уже показано в статусе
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
    // A5-26: центр по устойчивости, без таймаута; газ не центрируется.
    cal_center_begin(g_radio.center, CAL_CENTER_HOLD);
    cal_center_ignore(g_radio.center, static_cast<u8>(1u << CAL_THROTTLE));
    g_radio.switch_mask = 0;
    g_radio.shown_switches = 0;
    set_status("HOLD STICKS CENTER");
}

void radio_cal_cancel() {
    ensure_init();
    g_radio.step = RADIO_CAL_IDLE;
    set_status("CANCELED");
}

void radio_cal_feed(const StickSample& s) {
    ensure_init();

    if (g_radio.step == RADIO_CAL_CENTER) {
        // A5-26: ждём устойчивости всех профильных каналов. Таймаута нет:
        // выход - только по готовности (или Cancel).
        if (!cal_center_push(g_radio.center, s)) return;

        // Сообщаем о распознанных тумблерах (CH5+ не оси).
        const u8 sw = cal_center_switch_mask(g_radio.center);
        if (sw != g_radio.shown_switches) {
            g_radio.shown_switches = sw;
            if (sw) {
                u32 ch = 0;
                while (ch + 1 < CAL_CHANNELS && !((sw >> ch) & 1u)) ++ch;
                std::snprintf(g_radio.status, sizeof(g_radio.status),
                              "CH%u: SWITCH IGNORED", static_cast<unsigned>(ch + 1));
            }
        }
        if (!cal_center_done(g_radio.center)) return;

        CalCenterResult cr;
        cal_center_finish(g_radio.center, cr);
        for (u32 a = 0; a < CAL_AXES; ++a) {
            if ((cr.switch_mask >> a) & 1u) continue;   // тумблер не центр оси
            // Центр не должен слипаться с краями: cal_validate требует порядок.
            i16 c = cr.center[a];
            if (c < g_radio.draft.min[a] + 10) c = g_radio.draft.min[a] + 10;
            if (c > g_radio.draft.max[a] - 10) c = g_radio.draft.max[a] - 10;
            g_radio.draft.center[a] = c;
        }
        g_radio.switch_mask = cr.switch_mask;
        g_radio.step = RADIO_CAL_RANGE;
        begin_capture(RADIO_RANGE_SAMPLES);
        // Тумблеры не участвуют в захвате диапазона осей.
        cal_capture_ignore(g_radio.cap, static_cast<u8>(cr.switch_mask & 0x0Fu));
        set_status("MOVE ALL STICKS");
        return;
    }

    if (g_radio.step != RADIO_CAL_RANGE) return;
    if (cal_capture_full(g_radio.cap)) return;

    cal_capture_push(g_radio.cap, s);
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if ((g_radio.switch_mask >> a) & 1u) continue;   // тумблер не ось
        if (s.ch[a] < g_radio.live_min[a]) g_radio.live_min[a] = s.ch[a];
        if (s.ch[a] > g_radio.live_max[a]) g_radio.live_max[a] = s.ch[a];
    }
    if (!cal_capture_full(g_radio.cap)) return;

    // A5-26: частичный результат не применяется - каждая ось должна пройти.
    if (!cal_capture_apply_complete(g_radio.cap, g_radio.draft)) {
        // Не все оси двигались: окно заново, пользователь видит подсказку.
        begin_capture(RADIO_RANGE_SAMPLES);
        cal_capture_ignore(g_radio.cap, static_cast<u8>(g_radio.switch_mask & 0x0Fu));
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
    if (g_radio.step == RADIO_CAL_CENTER) return cal_center_progress(g_radio.center);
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
