#pragma once
#include "core/types.h"
#include "platform/hid.h"

namespace fs {

// A5-22: чистая логика калибровки пульта (без UI и без HID-драйвера).
// Mode 2: CH1 Roll, CH2 Pitch, CH3 Throttle, CH4 Yaw (ТЗ §2.8).
// Индексы осей CAL_ROLL..CAL_YAW совпадают с индексами StickSample.ch[0..3],
// поэтому калибровка применяется к семплу без перестановок.
// Модуль не зависит от SDL/OpenGL и тестируется на хосте (tests/test_calibration.cpp).

constexpr u32 CAL_AXES = 4;

constexpr u32 CAL_ROLL     = 0;
constexpr u32 CAL_PITCH    = 1;
constexpr u32 CAL_THROTTLE = 2;
constexpr u32 CAL_YAW      = 3;

// Номинальный диапазон CRSF/EdgeTX.
constexpr i16 CAL_RAW_MIN = 1000;
constexpr i16 CAL_RAW_MAX = 2000;

// Допустимые границы значений калибровки: чуть шире 1000..2000,
// т.к. endpoints 125% в Betaflight = 988..2012, а пульт может шуметь за края.
constexpr i16 CAL_RAW_LIMIT_LO = 800;
constexpr i16 CAL_RAW_LIMIT_HI = 2200;

// Версия раскладки: несовпадение при load = отказ (старый профиль не ломает загрузку).
// v1: без source_ch (порядок каналов считался AETR).
// v2 (A5-32): source_ch[CAL_AXES] — логическая ось -> индекс StickSample.ch.
constexpr u16 CAL_VERSION = 2;

// POD калибровки пульта. Все значения — raw us (как StickSample.ch),
// кроме version/source_ch/reverse_mask.
struct StickCalibration {
    u16 version;               // == CAL_VERSION
    // A5-32: какой канал отчёта питает логическую ось (0 Roll, 1 Pitch,
    // 2 Throttle, 3 Yaw). Применяется через hid_axis_map() до cal_apply.
    u8  source_ch[CAL_AXES];
    i16 min[CAL_AXES];         // снятый минимум
    i16 max[CAL_AXES];         // снятый максимум
    i16 center[CAL_AXES];      // центр (покой стика)
    i16 trim[CAL_AXES];        // подстройка центра; у газа сдвигает idle
    i16 deadband[CAL_AXES];    // мёртвая зона, raw us (0..500)
    i16 endpoint_lo[CAL_AXES]; // рабочий диапазон нормализации
    i16 endpoint_hi[CAL_AXES];
    u8  reverse_mask;          // bit i = инверсия оси i
};

static_assert(sizeof(StickCalibration) > 0, "StickCalibration: пустой тип");

// Betaflight-подобный пресет: центр 1500, ход 1000..2000, без trim/deadband/reverse.
StickCalibration cal_default();

// Reset к пресету (кнопка «Reset» в UI A5-15).
void cal_reset(StickCalibration& cal);

// Проверка структуры: версия, диапазоны, порядок min < center < max,
// endpoint_lo < center < endpoint_hi, допустимые trim/deadband/reverse_mask,
// source_ch в пределах CAL_CHANNELS и без дублей.
// Используется при загрузке профиля (A5-11/A5-19) и перед сохранением.
bool cal_validate(const StickCalibration& cal);

// Применение калибровки к одной оси. raw может быть любым f32
// (в т.ч. NaN/Inf) — на выходе всегда конечное значение в допуске.
//
// Центрированные оси (Roll/Pitch/Yaw):
//   c = center + trim (зажат в endpoints)
//   d = raw - c; |d| <= deadband → 0; иначе d сдвигается на deadband
//   out = d / (endpoint_hi - c - deadband)  при d > 0
//       = d / (c - endpoint_lo - deadband)  при d < 0
//   clamp [-1,1]; reverse инвертирует знак.
// Газ (Throttle):
//   lo = endpoint_lo + trim (idle)
//   t = (raw - lo) / (endpoint_hi - lo), clamp [0,1]
//   reverse: t = 1 - t
//   deadband гасит низ выхода: t < db → 0, иначе (t - db) / (1 - db)
// NaN, мусорные endpoints и неверный индекс оси → нейтраль (0).
f32 cal_apply_axis(const StickCalibration& cal, u32 axis, f32 raw);

// То же для массива первых 4 каналов и для семпла HID.
void cal_apply_raw(const StickCalibration& cal, const i16 raw[CAL_AXES], f32 out[CAL_AXES]);
void cal_apply(const StickCalibration& cal, const StickSample& s, f32 out[CAL_AXES]);

// --- Захват min/max/center из потока семплов (A5-22b) ---

// Окно захвата: до 512 семплов (при 100 Гц это ~5 с), по умолчанию 400.
constexpr u32 CAL_CAPTURE_MAX = 512;
constexpr u32 CAL_CAPTURE_DEFAULT = 400;

// Минимальный ход оси, чтобы считать «стик двигался», raw us.
constexpr i16 CAL_MOVE_MIN = 50;

// Доля отбрасываемых крайних семплов при робастном min/max (защита от выбросов).
constexpr u32 CAL_TRIM_PERCENT = 5;

// Накопитель окна калибровки. Хранит сырые отсчёты по осям.
struct CalCapture {
    u32 target;                        // сколько семплов нужно
    u32 count;                         // сколько уже набрано
    u8  ignore_mask;                   // A5-26: оси-тумблеры не участвуют
    i16 v[CAL_AXES][CAL_CAPTURE_MAX];   // отсчёты [ось][индекс]
};

// Результат окна.
struct CalCaptureResult {
    i16 min[CAL_AXES];     // робастный минимум (без 5% крайних)
    i16 max[CAL_AXES];     // робастный максимум
    i16 center[CAL_AXES];  // медиана (у газа — середина диапазона)
    u8  moved_mask;        // bit i: ход оси >= CAL_MOVE_MIN
    bool complete;         // окно набрано полностью
};

// Начать окно на window семплов (зажимается в [16, CAL_CAPTURE_MAX]).
void cal_capture_begin(CalCapture& cap, u32 window);

// A5-26: исключить оси из окна (bit a = ось a - тумблер). Игнорируемая ось
// пишется как нейтраль 1500: не двигается и не попадает в cal_capture_apply.
// Вызывать после cal_capture_begin (begin сбрасывает маску).
void cal_capture_ignore(CalCapture& cap, u8 mask);

// Добавить семпл. false, если окно уже полно (семпл игнорируется).
bool cal_capture_push(CalCapture& cap, const StickSample& s);

bool cal_capture_full(const CalCapture& cap);

// Посчитать результат окна. true только при полном окне; out заполняется
// и при неполном (complete=false), чтобы UI мог показать прогресс.
bool cal_capture_finish(const CalCapture& cap, CalCaptureResult& out);

// Записать в калибровку двигавшиеся оси: min/max/center и endpoints =
// снятые min/max. Остальные оси и trim/deadband/reverse не трогаются.
// false, если окно неполно или всё стоит. Низкоуровневый примитив.
bool cal_capture_apply(const CalCapture& cap, StickCalibration& cal);

// Политика мастера (A7-12 F06): применяется только полный результат -
// каждая не игнорируемая ось должна двигаться, иначе false и калибровка
// не меняется. Частичный захват не принимается.
bool cal_capture_apply_complete(const CalCapture& cap, StickCalibration& cal);

// --- A5-26: классификация каналов, захват центра, автодетект осей ---
// По мотивам A7-12 (audit/2026-12-14_08-34-32/radio-calibration-research.md):
// не доверять индексу канала, классифицировать дискретные каналы, захватывать
// центр по стабильности, детектировать оси направленными действиями.

// A5-35: StickSample.ch[0..15] — все 16 каналов отчёта/слотов. Оси стиков
// ищутся среди пропорциональных каналов; тумблеры и кнопки (в т.ч. CH9/CH10,
// которые Classic-отчёт присылает битами buttons) классифицируются как
// дискретные и не считаются осями. Маски каналов поэтому 16-битные.
constexpr u32 CAL_CHANNELS = 16;

// Захват центра: канал устоялся, когда значение держится в допуске
// CAL_CENTER_TOL от медианы окна и медиана не уезжает от опоры серии
// (защита от дрейфа), подряд CAL_CENTER_HOLD семплов (400 мс при 60 Гц).
// Таймаута нет: захват завершается только по устойчивости,
// отмена - пользователем (radio_cal_cancel).
constexpr i16 CAL_CENTER_TOL  = 25;   // допуск, raw us (~5% хода)
constexpr u32 CAL_CENTER_HOLD = 24;   // подряд семплов в допуске
constexpr u32 CAL_CENTER_WIN  = 16;   // окно медианы центра

// Классификация канала по кластерам значений.
constexpr i16 CAL_LEVEL_TOL    = 30;  // допуск одного кластера, raw us
constexpr u32 CAL_LEVEL_MAX    = 8;   // максимум запоминаемых кластеров
constexpr u8  CAL_LEVEL_CONFIRM = 3;  // семплов для подтверждения кластера
constexpr i16 CAL_SWITCH_SPAN  = 200; // минимальный размах дискретного канала
// Покрытие хода: доля занятых корзин по 25 us между p5 и p95.
// Пропорциональный канал заполняет ход непрерывно, тумблер - только позиции.
constexpr i32 CAL_COVER_BIN = 25;     // корзина покрытия, raw us
constexpr u32 CAL_COVER_PROP_PCT = 40; // покрытие >= 40% -> пропорциональный

// Гистограмма значений канала: p5/p95 дают робастные края, а память не
// зависит от длительности захвата (никаких окон-таймаутов).
constexpr u32 CAL_HIST_BINS = 96;     // 96 бинов по 16 us покрывают 800..2336
constexpr i32 CAL_HIST_BIN  = 16;     // raw us на бин

// Минимальный ход оси для «полного» прохода: меньше - прогресс RANGE не
// считается полным. A5-35: полнота хода больше НЕ требуется для сохранения.
constexpr i16 CAL_AXIS_MIN_SPAN = 300;

// A5-35: минимальный невырожденный ход оси. Ход меньше порога - шум/дрожание
// (канал непригоден как ось), но и неполный ход (1200..1800) принимается.
constexpr i16 CAL_AXIS_MIN_VALID_SPAN = 50;

// Тип канала (A7-12 §5): переключатели и кнопки - не стики.
enum CalChannelKind : u8 {
    CAL_CH_NONE = 0,      // данных ещё нет
    CAL_CH_STATIC,        // не двигается (шум)
    CAL_CH_PROPORTIONAL,  // стик, потенциометр, слайдер
    CAL_CH_2POS,          // двухпозиционный тумблер
    CAL_CH_3POS,          // трёхпозиционный
    CAL_CH_MOMENTARY,     // кнопка с возвратом
    CAL_CH_NPOS           // 4..8 позиций
};

// Наблюдатель одного канала: диапазон, кластеры значений и их вес.
// is_switch/is_prop - sticky (гистерезис): решение не отменяется шумом.
struct CalChannelWatch {
    i16 lo, hi;                   // наблюдаемый диапазон
    i16 last;                     // последнее значение
    u32 count;                    // всего семплов
    u64 cover;                    // занятые корзины по 25 us: покрытие хода
    u8  level_count;              // подтверждённых кластеров
    u8  positions;                // кластеров, далёких от остальных (позиции)
    i16 level[CAL_LEVEL_MAX];     // значения кластеров
    u32 weight[CAL_LEVEL_MAX];    // семплов в кластере
    i16 cand;                     // кандидат в новый кластер
    u8  cand_count;               // сколько подряд семплов у кандидата
    bool is_switch;               // sticky: канал дискретный
    bool is_prop;                 // sticky: кластеров больше, чем у тумблера
};

void cal_watch_reset(CalChannelWatch& w);
void cal_watch_push(CalChannelWatch& w, i16 v);
// Классификация по накопленным данным (STATIC/PROP/2POS/3POS/MOMENTARY/NPOS).
CalChannelKind cal_watch_kind(const CalChannelWatch& w);

// Нормализация aux/кнопок относительно базовой линии: «нажато» - это
// отклонение от покоя в любую сторону (1000 или 2000 - не важно).
i16 cal_aux_baseline(const CalChannelWatch& w);         // самый весомый кластер
bool cal_aux_active(const CalChannelWatch& w, i16 v);   // |v - baseline| > допуска
i32 cal_aux_position(const CalChannelWatch& w, i16 v);  // 0..N-1 или -1

// ── Первый шаг мастера: активность по всем 16 каналам («покрути стики») ──
// Пользователь крутит стики от центра, затем Enter. Таймаута и фиксированного
// окна нет: O(1) памяти на канал. A5-35: кандидаты в оси - только
// пропорциональные каналы (плавный ход, покрытие), тумблеры/кнопки/статик
// исключены; полнота хода до 1000/2000 не требуется.
struct CalRange {
    u32 count;                             // семплов
    u16 hist[CAL_CHANNELS][CAL_HIST_BINS];  // распределение значений
    CalChannelWatch watch[CAL_CHANNELS];    // классификация тумблеров/кнопок
};

struct CalRangeResult {
    i16 min[CAL_CHANNELS];   // робастный минимум (p5); фактические края
    i16 max[CAL_CHANNELS];   // робастный максимум (p95)
    i16 center[CAL_CHANNELS];// медиана (p50), фактические значения и при неполном ходе
    i16 travel[CAL_CHANNELS];// max - min (ход канала)
    u16 switch_mask;         // тумблеры/кнопки: не оси
    u16 moved_mask;          // невырожденный ход (>= CAL_AXIS_MIN_VALID_SPAN), не тумблер
    u32 moved_count;
    u16 candidate_mask;      // A5-35: пропорциональные кандидаты в оси
    u32 candidate_count;
    bool complete;           // moved_count >= CAL_AXES (все оси имеют ход)
};

void cal_range_begin(CalRange& r);
// Окно не ограничено: всегда true, конец - по решению пользователя.
bool cal_range_push(CalRange& r, const i16 channels[CAL_CHANNELS]);
bool cal_range_push(CalRange& r, const StickSample& s);
// Робастные края, центр, маски тумблеров/кандидатов и полнота. По Enter.
void cal_range_finish(const CalRange& r, CalRangeResult& out);

// Захват центра без таймаута. Каждый канал ch[0..15] держит медиану окна
// (центр) и серию устойчивости: значение в допуске от медианы, медиана - в
// допуске от опоры серии. Выход из допуска (дрейф, движение, спайк)
// начинает серию заново. Тумблеры и явно исключённые каналы (газ) не
// участвуют в условии готовности.
struct CalCenter {
    u32 hold;                          // требуемая серия
    u32 count;                         // всего семплов
    u32 win_count;                     // заполненность окна медианы
    u32 win_pos;                       // позиция в кольцевом окне
    i16 win[CAL_CHANNELS][CAL_CENTER_WIN];
    i16 med[CAL_CHANNELS];             // медиана окна (центр)
    i16 run_med[CAL_CHANNELS];         // медиана в начале серии (защита от дрейфа)
    u32 stable[CAL_CHANNELS];          // длина серии в допуске
    CalChannelWatch watch[CAL_CHANNELS];
    u16 ignore_mask;                  // bit c: не ждать канал (газ)
    bool done;
};

void cal_center_begin(CalCenter& c, u32 hold);
// Исключить каналы из условия готовности (например, газ: 1<<CAL_THROTTLE).
// Вызывать после begin.
void cal_center_ignore(CalCenter& c, u16 channel_mask);
// true, если семпл принят; false - захват уже завершён.
bool cal_center_push(CalCenter& c, const StickSample& s);
bool cal_center_done(const CalCenter& c);
// 0..1: худший прогресс среди профильных (не тумблер/не ignore) каналов.
f32  cal_center_progress(const CalCenter& c);
u16  cal_center_switch_mask(const CalCenter& c);   // bit c: тумблер
u16  cal_center_prop_mask(const CalCenter& c);     // bit c: профильный канал

struct CalCenterResult {
    i16 center[CAL_CHANNELS];   // медиана по каналам
    u16 switch_mask;           // тумблеры, исключённые из калибровки осей
    u16 ignore_mask;           // явно исключённые каналы (газ)
    u16 prop_mask;             // профильные каналы (ни тумблер, ни ignore)
    bool done;
};

// true только при завершённом захвате; out заполняется и при неполном,
// чтобы UI мог показать прогресс.
bool cal_center_finish(const CalCenter& c, CalCenterResult& out);

// --- A5-26: пошаговый автодетект осей ---

// Порядок мастера: СНАЧАЛА полный диапазон (CalRange), ЗАТЕМ каждая ось
// отдельно (CalDetect) - по одному действию пользователя:
//   «левый стик влево-вправо»  -> YAW,
//   «левый стик вверх-вниз»    -> THROTTLE,
//   «правый стик влево-вправо» -> ROLL,
//   «правый стик вверх-вниз»   -> PITCH.
// Ось определяется по фактическому движению любого канала ch[0..15]:
// порядок каналов (AETR/TAER/...) и «левый стик = CH1..4» не предполагаются.
//
// Ход канала = p95 - p5 (робастная амплитуда, спайк не расширяет). Канал
// назначается оси, если его ход >= CAL_AXIS_MIN_VALID_SPAN (неполный ход тоже
// принимается) и минимум вдвое больше второго претендента. Устойчивость:
// движение было CAL_DETECT_HOLD семплов. Если задан candidate_mask (A5-35),
// осью может стать только пропорциональный кандидат из шага «покрути стики».
// Таймаута нет: шаг завершает пользователь (Enter = подтвердить/повторить).
// Инверсия - по доминирующему отклонению от baseline в сторону,
// противоположную ожидаемой (симметричный ход инверсию не определяет -
// правится в REVIEW).
constexpr u32 CAL_DETECT_HOLD = 2;    // семплов движения для устойчивости

enum CalDetectStatus : u8 {
    CAL_DETECT_NONE = 0,   // данных ещё нет
    CAL_DETECT_FOUND,      // канал найден
    CAL_DETECT_RETRY,      // движения нет: повтори шаг
    CAL_DETECT_CONFLICT    // канал занят другой осью или два канала спорят
};

struct CalDetectResult {
    CalDetectStatus status;
    u32 axis;             // текущая ось
    u8  channel;          // лучший канал (0..15), валиден при FOUND
    bool inverted;        // движение против ожидаемого направления оси
    i16 travel;           // ход лучшего канала, raw us
    u8  rival;            // второй претендент (CONFLICT), 0xFF = нет
    i16 rival_travel;
    u32 conflict_axis;    // ось, за которой уже закреплён канал (CONFLICT)
};

// Сессия детекта: переживает шаги и хранит назначения осей.
// Ожидаемое положительное направление осей: Roll вправо, Pitch вверх,
// Throttle вверх, Yaw вправо; обратное движение даёт inverted.
struct CalDetect {
    bool session;                          // сессия начата
    u32 axis;                              // текущий шаг
    i16 baseline[CAL_CHANNELS];             // покой на шаге
    u16 hist[CAL_CHANNELS][CAL_HIST_BINS];  // распределение значений шага
    u32 count;                             // семплов шага
    u32 move_cnt[CAL_CHANNELS];             // семплов с ходом > CAL_MOVE_MIN
    i32 rest_sum[CAL_CHANNELS];             // сумма значений в покое
    u32 rest_n[CAL_CHANNELS];               // семплов в покое
    i16 noise[CAL_CHANNELS];                // макс. отклонение в покое
    CalChannelWatch watch[CAL_CHANNELS];
    u16 switch_mask;                       // bit c: тумблер (из захвата центра)
    u16 candidate_mask;                    // A5-35: bit c: пропорциональный кандидат
    u8  assigned[CAL_AXES];                 // назначенный канал + 1 (0 = нет)
    u8  assigned_inv;                      // bit a: инверсия оси a
    i16 assigned_rest[CAL_AXES];            // центр канала оси при назначении
    i16 assigned_p5[CAL_AXES];              // робастные края шага назначения
    i16 assigned_p95[CAL_AXES];
    i16 assigned_noise[CAL_AXES];           // шум покоя канала (deadband)
    u8  solved_mask;                       // bit a: ось назначена
};

// Сброс сессии (назначения, наблюдения). Вызывать перед первым begin;
// begin на «чистой» структуре делает это сам.
void cal_detect_reset(CalDetect& d);

// Исключить каналы-тумблеры (маска из cal_center_switch_mask/range.switch_mask).
// Переживает шаги; cal_detect_reset сбрасывает.
void cal_detect_ignore_switches(CalDetect& d, u16 switch_mask);

// A5-35: ограничить поиск оси пропорциональными кандидатами шага «покрути
// стики» (CalRangeResult.candidate_mask). mask == 0 - без ограничения
// (старое поведение, тумблеры всё равно исключены). Переживает шаги.
void cal_detect_set_candidates(CalDetect& d, u16 candidate_mask);

// Начать шаг для оси axis (CAL_ROLL..CAL_YAW); baseline - текущие 16 каналов.
void cal_detect_begin(CalDetect& d, u32 axis, const i16 baseline[CAL_CHANNELS]);

// Подать семпл шага. Окно не ограничено (никаких таймаутов); false только
// без начатой сессии или при null-канале.
bool cal_detect_push(CalDetect& d, const i16 channels[CAL_CHANNELS]);
bool cal_detect_push(CalDetect& d, const StickSample& s);

CalDetectResult cal_detect_result(const CalDetect& d);

// Зафиксировать результат шага: назначить канал оси, сохранить p5/p95 и
// покой. confirm=true разрешает конфликт (дубликат канала или два канала
// на одну ось) после явного подтверждения пользователя.
bool cal_detect_commit(CalDetect& d, bool confirm = false);

// Заполнить StickCalibration по итогам мастера: endpoints - фактические
// min/max из CalRangeResult (объединяются с краями шага оси), center - покой
// оси, deadband - из шума покоя, reverse_mask - из знака движения.
// Газ односторонний: endpoint_lo = idle, center = середина диапазона.
// trim не трогается.
//
// A5-35: нужны все 4 назначенные оси и невырожденные диапазоны каждой
// (span >= CAL_AXIS_MIN_VALID_SPAN). Полнота хода до 1000/2000 НЕ требуется:
// неполный ход 1200..1800 принимается, вырожденный/шумовой - false.
// A5-32: раскладка канал -> ось пишется в cal.source_ch (для hid_axis_map).
bool cal_detect_fill(const CalDetect& d, const CalRangeResult& range,
                     StickCalibration& cal);

// A5-35: критерий SAVE для UI. true, если калибровка валидна и рабочий
// диапазон каждой оси не вырожден (endpoint span >= CAL_AXIS_MIN_VALID_SPAN).
// Назначенность осей проверяет мастер (CalDetect.solved_mask / cal_detect_fill);
// полнота хода до 1000/2000 не требуется.
bool cal_can_save(const StickCalibration& cal);

// --- Сериализация POD в профиль (A5-22d/A5-32) ---

// v1 (59 байт): version(2) + 7 массивов по 4 i16 + reverse_mask(1).
constexpr u32 CAL_BLOB_SIZE_V1 = 2 + CAL_AXES * 2 * 7 + 1;
// v2 (63 байта): version(2) + source_ch(4) + 7 массивов по 4 i16 + reverse(1).
constexpr u32 CAL_BLOB_SIZE = 2 + CAL_AXES + CAL_AXES * 2 * 7 + 1;

// Little-endian сериализация в буфер профиля. cal_save пишет текущую версию
// (v2) и отказывает для невалидной калибровки или короткого буфера.
// cal_load принимает v1 (порядок каналов AETR 0..3) и v2, проверяет версию
// и валидирует результат, при ошибке cal не меняется.
bool cal_save(const StickCalibration& cal, u8* buf, u32 len);
bool cal_load(StickCalibration& cal, const u8* buf, u32 len);

} // namespace fs
