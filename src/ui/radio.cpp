#include "ui/radio.h"
#include "config/drone_profile.h"
#include "config/radio_calibration.h"
#include "ui/calibration.h"
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Размах оси, при котором полоса прогресса шага RANGE считается полной.
constexpr f32 RADIO_SPAN_TARGET = 700.0f;

// Предел deadband в UI (cal_validate допускает до 500).
constexpr f32 RADIO_DEADBAND_MAX = 200.0f;

// A5-32: порядок подсказок автодетекта (Mode 2). Ось не предполагается по
// номеру канала - пользователь двигает названный стик, детект ищет канал.
constexpr u32 RADIO_DETECT_ORDER[CAL_AXES] = {
    CAL_YAW,       // левый стик влево-вправо
    CAL_THROTTLE,  // левый стик вверх-вниз
    CAL_ROLL,      // правый стик влево-вправо
    CAL_PITCH     // правый стик вверх-вниз
};

struct RadioState {
    StickCalibration draft;      // черновик мастера
    RadioCalStep step;
    CalRange range;              // шаг RANGE: гистограммы и классификация
    CalRangeResult range_res;    // итог RANGE (после Enter)
    CalDetect detect;            // шаг DETECT: сессия назначений осей
    u32 detect_pos;              // 0..CAL_AXES: текущий подшаг
    bool draft_filled;           // cal_detect_fill прошёл: SAVE разрешён
    CalChannelWatch monitor[CAL_CHANNELS];  // живая классификация панели
    StickSample last;            // последний семпл (панель/базовая линия)
    bool has_last;
    f32 deadband;                // общий deadband-слайдер шага REVIEW
    char status[48];
};

RadioState g_radio;
bool g_radio_ready = false;

void ensure_init() {
    if (g_radio_ready) return;
    // Калибровка живёт в профиле (A2-15), здесь только состояние мастера.
    g_radio.draft = drone_profile_current().radio_cal;
    g_radio.step = RADIO_CAL_IDLE;
    g_radio.detect_pos = 0;
    g_radio.draft_filled = false;
    g_radio.deadband = 0.0f;
    g_radio.status[0] = '\0';
    g_radio.has_last = false;
    std::memset(&g_radio.last, 0, sizeof(g_radio.last));
    std::memset(&g_radio.range_res, 0, sizeof(g_radio.range_res));
    cal_range_begin(g_radio.range);
    cal_detect_reset(g_radio.detect);
    for (u32 c = 0; c < CAL_CHANNELS; ++c) cal_watch_reset(g_radio.monitor[c]);
    g_radio_ready = true;
}

void set_status(const char* s) {
    std::snprintf(g_radio.status, sizeof(g_radio.status), "%s", s ? s : "");
}

// source_ch профиля -> hid_axis_map (перестановка до cal_apply и до UI).
void apply_axis_map(const StickCalibration& cal) {
    HidAxisMap m{};
    for (u32 a = 0; a < CAL_AXES; ++a) m.source_ch[a] = cal.source_ch[a];
    hid_set_axis_map(m);
}

// A5-35: калибровка видит все 16 слотов. Classic/advanced с < 8 осями
// присылает CH9..CH16 битами buttons, а не осями: показываем и классифицируем
// их как каналы 1000/2000, чтобы кнопки были видны и не попали в оси.
StickSample channel_view(const StickSample& s) {
    StickSample v = s;
    u32 axes = s.axis_count != 0 ? s.axis_count : 8;
    if (axes > CAL_CHANNELS) axes = CAL_CHANNELS;
    for (u32 ch = 8; ch < CAL_CHANNELS; ++ch) {
        if (ch >= axes) v.ch[ch] = ((s.buttons >> (ch - 8)) & 1u) ? 2000 : 1000;
    }
    return v;
}

u32 detect_axis_at(u32 pos) {
    return pos < CAL_AXES ? RADIO_DETECT_ORDER[pos] : 0xFFFFFFFFu;
}

void detect_begin() {
    const u32 axis = detect_axis_at(g_radio.detect_pos);
    if (axis >= CAL_AXES) return;
    cal_detect_begin(g_radio.detect, axis,
                     g_radio.has_last ? g_radio.last.ch : nullptr);
}

// A5-35: достигнуты ли номинальные края 1000/2000. Нет - REVIEW показывает
// предупреждение о неполном ходе, но SAVE не блокирует.
bool calibration_reaches_edges(const StickCalibration& c) {
    constexpr i16 EDGE_SLACK = 100;   // допуск на 125%/шум у краёв
    for (u32 a = 0; a < CAL_AXES; ++a) {
        if (c.endpoint_lo[a] > CAL_RAW_MIN + EDGE_SLACK) return false;
        if (c.endpoint_hi[a] < CAL_RAW_MAX - EDGE_SLACK) return false;
    }
    return true;
}

void enter_review() {
    g_radio.step = RADIO_CAL_REVIEW;
    g_radio.draft_filled = cal_detect_fill(g_radio.detect, g_radio.range_res, g_radio.draft);
    if (g_radio.draft_filled) {
        g_radio.deadband = static_cast<f32>(g_radio.draft.deadband[0]);
        // A5-35: неполный ход - предупреждение, но SAVE разрешён.
        set_status(calibration_reaches_edges(g_radio.draft) ? "CHECK AND SAVE"
                                                            : "PARTIAL RANGE - SAVE OK");
    } else {
        set_status("MAPPING INCOMPLETE");
    }
}

void detect_advance() {
    ++g_radio.detect_pos;
    if (g_radio.detect_pos >= CAL_AXES) {
        enter_review();
        return;
    }
    detect_begin();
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
    // A5-32: раскладка каналов вступает в силу сразу (до cal_apply).
    apply_axis_map(cal);
    return true;
}

void radio_cal_clear() {
    radio_cal_reset();   // удаляет ace_radio.cal
    DroneProfile prof = drone_profile_current();
    prof.radio_cal = cal_default();
    prof.radio_cal_valid = false;
    drone_profile_apply(prof);
    hid_set_axis_map(hid_axis_map_default());
}

void radio_cal_start() {
    ensure_init();
    g_radio.draft = radio_cal_current();
    g_radio.deadband = static_cast<f32>(g_radio.draft.deadband[0]);
    g_radio.step = RADIO_CAL_RANGE;
    g_radio.detect_pos = 0;
    g_radio.draft_filled = false;
    std::memset(&g_radio.range_res, 0, sizeof(g_radio.range_res));
    cal_range_begin(g_radio.range);
    cal_detect_reset(g_radio.detect);
    set_status("MOVE ALL STICKS");
}

void radio_cal_cancel() {
    ensure_init();
    g_radio.step = RADIO_CAL_IDLE;
    g_radio.draft_filled = false;
    set_status("CANCELED");
}

void radio_cal_feed(const StickSample& s) {
    ensure_init();
    // A5-35: CH9..CH16 из buttons раскладываются в слоты 8..15.
    const StickSample view = channel_view(s);
    g_radio.last = view;
    g_radio.has_last = true;

    // Панель каналов классифицируется всегда (в т.ч. вне мастера), чтобы
    // CH5+ показывались как SWITCH/MOMENTARY, а не как оси.
    for (u32 c = 0; c < CAL_CHANNELS; ++c) cal_watch_push(g_radio.monitor[c], view.ch[c]);

    if (g_radio.step == RADIO_CAL_RANGE) {
        cal_range_push(g_radio.range, view);
    } else if (g_radio.step == RADIO_CAL_DETECT) {
        cal_detect_push(g_radio.detect, view);
    }
}

RadioCalStep radio_cal_step() {
    ensure_init();
    return g_radio.step;
}

const char* radio_cal_status() {
    ensure_init();
    return g_radio.status;
}

// --- Шаг RANGE -------------------------------------------------------------

f32 radio_cal_range_progress(u32 channel) {
    ensure_init();
    if (channel >= CAL_CHANNELS) return 0.0f;
    const CalChannelWatch& w = g_radio.range.watch[channel];
    if (w.is_switch) return 0.0f;   // тумблер не ось
    const i32 span = static_cast<i32>(w.hi) - w.lo;
    if (span <= 0) return 0.0f;
    f32 t = static_cast<f32>(span) / RADIO_SPAN_TARGET;
    if (t > 1.0f) t = 1.0f;
    return t;
}

bool radio_cal_channel_is_switch(u32 channel) {
    ensure_init();
    if (channel >= CAL_CHANNELS) return false;
    return g_radio.monitor[channel].is_switch;
}

void radio_cal_range_finish() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_RANGE) return;
    cal_range_finish(g_radio.range, g_radio.range_res);
    g_radio.step = RADIO_CAL_DETECT;
    g_radio.detect_pos = 0;
    // Тумблеры из RANGE не участвуют в автодетекте осей, а оси ищутся
    // только среди пропорциональных кандидатов шага «покрути стики» (A5-35).
    cal_detect_ignore_switches(g_radio.detect, g_radio.range_res.switch_mask);
    cal_detect_set_candidates(g_radio.detect, g_radio.range_res.candidate_mask);
    detect_begin();
    set_status(g_radio.range_res.complete ? "RANGE OK" : "RANGE PARTIAL");
}

// --- Шаг DETECT ------------------------------------------------------------

u32 radio_cal_detect_axis() {
    ensure_init();
    return g_radio.step == RADIO_CAL_DETECT ? detect_axis_at(g_radio.detect_pos)
                                            : 0xFFFFFFFFu;
}

u32 radio_cal_detect_step_no() {
    ensure_init();
    return g_radio.detect_pos < CAL_AXES ? g_radio.detect_pos + 1 : CAL_AXES;
}

u32 radio_cal_detect_channel() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return 0xFF;
    return cal_detect_result(g_radio.detect).channel;
}

bool radio_cal_detect_inverted() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return false;
    return cal_detect_result(g_radio.detect).inverted;
}

u8 radio_cal_detect_status() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return CAL_DETECT_NONE;
    return static_cast<u8>(cal_detect_result(g_radio.detect).status);
}

void radio_cal_detect_next() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return;
    const CalDetectResult r = cal_detect_result(g_radio.detect);
    if (r.status == CAL_DETECT_FOUND) {
        if (cal_detect_commit(g_radio.detect)) detect_advance();
        else set_status("COMMIT FAILED");
        return;
    }
    if (r.status == CAL_DETECT_CONFLICT) {
        set_status("CONFLICT - RETRY OR SKIP");
        return;
    }
    set_status("NO MOVEMENT - RETRY");
}

void radio_cal_detect_retry() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return;
    detect_begin();
    set_status("TRY AGAIN");
}

void radio_cal_detect_skip() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_DETECT) return;
    detect_advance();
}

// --- Шаг REVIEW ------------------------------------------------------------

const StickCalibration& radio_cal_draft() {
    ensure_init();
    return g_radio.draft;
}

u32 radio_cal_axis_channel(u32 axis) {
    ensure_init();
    if (axis >= CAL_AXES || g_radio.detect.assigned[axis] == 0) return 0xFF;
    return static_cast<u32>(g_radio.detect.assigned[axis] - 1);
}

bool radio_cal_can_save() {
    ensure_init();
    if (g_radio.step != RADIO_CAL_REVIEW) return false;
    // A5-35: все 4 оси назначены (draft_filled) и диапазоны не вырождены.
    // Полнота хода до 1000/2000 не требуется - неполный ход сохраняется.
    return g_radio.draft_filled && cal_can_save(g_radio.draft);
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
    // Маппинг отброшен: SAVE недоступен до нового прохода DETECT.
    g_radio.detect.solved_mask = 0;
    g_radio.draft_filled = false;
    g_radio.deadband = 0.0f;
    set_status("DEFAULTS - NOT SAVED");
}

bool radio_cal_draft_commit() {
    ensure_init();
    if (!radio_cal_can_save()) {
        set_status("SAVE DISABLED");
        return false;
    }
    if (!radio_cal_commit(g_radio.draft)) {
        set_status("SAVE FAILED");
        return false;
    }
    g_radio.step = RADIO_CAL_IDLE;
    g_radio.draft_filled = false;
    set_status("SAVED");
    return true;
}

// --- Панель каналов --------------------------------------------------------

const StickSample& radio_cal_sample() {
    ensure_init();
    return g_radio.last;
}

i16 radio_cal_channel_value(u32 ch) {
    ensure_init();
    if (ch < CAL_CHANNELS) return g_radio.has_last ? g_radio.last.ch[ch] : 1500;
    if (ch < 16) return radio_cal_button_pressed(ch) ? 2000 : 1000;
    return 1500;
}

CalChannelKind radio_cal_channel_kind(u32 ch) {
    ensure_init();
    if (ch >= CAL_CHANNELS) return CAL_CH_NONE;   // CH9+ - кнопки
    return cal_watch_kind(g_radio.monitor[ch]);
}

bool radio_cal_button_pressed(u32 ch) {
    ensure_init();
    if (ch < 8 || ch >= 16 || !g_radio.has_last) return false;
    return ((g_radio.last.buttons >> (ch - 8)) & 1u) != 0;
}

} // namespace fs
