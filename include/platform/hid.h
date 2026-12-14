#pragma once
#include "core/types.h"

namespace fs {

// ── A4-21: StickSample v2 ─────────────────────────────────────────────
//
// Раскладка входного отчёта пульта. Classic и Advanced различаются и
// порядком полей, и числом осей, поэтому layout хранится в семпле:
//   CLASSIC  — EdgeTX USB Joystick «Classic»: 3 байта кнопок, затем 8 × u16;
//   ADVANCED — EdgeTX «Advanced»: N × u16 осей, затем кнопки (до 4 байт),
//              батарея и (опционально) D-pad.
enum HidLayout : u8 {
    HID_LAYOUT_UNKNOWN  = 0,   // не определена (эмулятор, SDL gamepad, replay v1)
    HID_LAYOUT_CLASSIC  = 1,
    HID_LAYOUT_ADVANCED = 2
};

// A4-21: StickSample v2 (major change, согласован оркестратором).
// Было: u64 t_us; i16 ch[8]; u16 buttons; u8 seq.
// Стало: ch[16] (Advanced отдаёт до 16 осей), buttons u32 (EdgeTX classic
// шлёт 24 бита, advanced до 32), axis_count/layout описывают отчёт.
// Структура остаётся POD: очередь ввода и replay копируют её побайтно.
// sizeof = 48 (u64 + 32 + u32 + 3 × u8 + выравнивание).
struct StickSample {
    u64 t_us;        // монотонная метка времени, мкс
    i16 ch[16];      // каналы 1000..2000; индекс = позиция в отчёте.
                     // Неиспользованные слоты = 1500 (нейтраль).
    u32 buttons;     // кнопки EdgeTX: bit0 = CH9, bit1 = CH10, ... (см. ниже)
    u8  axis_count;  // сколько осей реально в отчёте (classic: 8, advanced: N)
    u8  layout;      // HidLayout
    u8  seq;         // порядковый номер отчёта (диагностика потерь)
};

class IHid {
public:
    virtual ~IHid() = default;
    virtual bool open() = 0;
    virtual void close() = 0;
    virtual bool poll(StickSample& out) = 0;   // не блокирует
    virtual const char* name() const = 0;
};

IHid* hid_create_native();       // TASK-14: raw HID
IHid* hid_create_web();          // TASK-14: WebHID
IHid* hid_create_fallback();     // SDL Gamepad
IHid* hid_create_emulator();     // TASK-08a: клавиатура

// ── A4-21: разбор input report пульта ──────────────────────────────────
//
// Оси EdgeTX 11-битные: 0..2048, центр 1024 (channelOutputs + 1024) →
// 1000..2000, центр 1500 (A7-12-F01). Инверсия 2048 - value в базовом пути
// не применяется: это опция Inversion EdgeTX, реверс делает калибровка.
//
// Кнопки: EdgeTX отдаёт их отдельным битовым полем, а не осями.
// Classic: 24 бита (CH9..CH32), advanced: до 32 бит. Mapping логических
// CH9..CH16 = младшие 8 бит buttons (CH9 = bit0, CH10 = bit1, ... CH16 = bit7),
// дальше CH17..CH32 = bit8..bit23 (и bit24..31 в advanced). Это ровно порядок
// EdgeTX: канал N+8 → кнопка N (usb_joystick.cpp: channelOutputs[i+8] > 0).

// A4-22: описание одной оси из HID report descriptor: логический диапазон
// (Logical Minimum/Maximum), ширина поля в битах (Report Size) и его
// смещение в payload отчёта (в битах от первого байта после report ID,
// LSB-first внутри отчёта). flags & HID_AXIS_SIGNED = значение знаковое
// (two's complement, Logical Minimum < 0).
constexpr u32 HID_DESC_AXES_MAX = 16;
constexpr u8 HID_AXIS_SIGNED = 0x01;

struct HidAxisSpec {
    i32 min;          // Logical Minimum
    i32 max;          // Logical Maximum
    u16 bit_offset;   // смещение поля в payload, бит (0 = первый бит)
    u8  bit_size;     // ширина поля, бит (1..32)
    u8  flags;        // HID_AXIS_SIGNED
};

// Описание отчёта из HID report descriptor (Windows HidP_*, WebHID
// collections, Linux HIDIOCGRDESC). prefix_bytes: Windows/Linux read()
// отдаёт report ID первым байтом, если он есть в дескрипторе; WebHID
// передаёт reportId отдельно от data.
//
// A4-22: axis[]/axis_specs заполняет hid_parse_report_descriptor(). Если
// axis_specs == 0 (дескриптор недоступен, старый вызов, WebHID/эмулятор),
// hid_parse_report работает по прежним правилам (AUTO по длине / 11-бит
// classic). Существующие поля layout/axis_count/button_bytes/prefix_bytes
// сохранены для совместимости; агрегатная инициализация
// { layout, axis_count, button_bytes, prefix_bytes } допустима — остальное
// зануляется.
struct HidReportDesc {
    u8 layout;        // HidLayout
    u8 axis_count;    // число осей отчёта (classic: 8)
    u8 button_bytes;  // ширина поля кнопок (classic: 3, advanced: 1..4)
    u8 prefix_bytes;  // байт перед полезными данными (report ID)
    // A4-22: descriptor-driven описание осей и поля кнопок.
    u8  axis_specs;          // число заполненных axis[] (0 = legacy/AUTO)
    u8  reserved0;
    u8  reserved1;
    u8  reserved2;
    u32 signed_mask;         // bit i = ось i знаковая
    u16 button_bit_offset;   // смещение поля кнопок в payload, бит
    u16 button_bit_size;     // число бит поля кнопок (до 32)
    HidAxisSpec axis[HID_DESC_AXES_MAX];

    // Конструкторы: {} даёт AUTO/legacy, а привычная запись
    // { layout, axis_count, button_bytes, prefix_bytes } (A4-21) продолжает
    // компилироваться и зануляет новое описание.
    HidReportDesc()
        : layout(HID_LAYOUT_UNKNOWN), axis_count(0), button_bytes(0),
          prefix_bytes(0), axis_specs(0), reserved0(0), reserved1(0),
          reserved2(0), signed_mask(0), button_bit_offset(0),
          button_bit_size(0), axis() {}
    HidReportDesc(u8 l, u8 axes, u8 buttons_b, u8 prefix)
        : layout(l), axis_count(axes), button_bytes(buttons_b),
          prefix_bytes(prefix), axis_specs(0), reserved0(0), reserved1(0),
          reserved2(0), signed_mask(0), button_bit_offset(0),
          button_bit_size(0), axis() {}
};

HidReportDesc hid_report_desc_default();   // все нули + layout UNKNOWN = AUTO
void hid_set_report_desc(const HidReportDesc& desc);
const HidReportDesc& hid_report_desc();

// A4-21: разбор сырого HID report descriptor (Windows
// IOCTL_HID_GET_REPORT_DESCRIPTOR, Linux HIDIOCGRDESC, тесты/WebHID collections).
// Определяет порядок полей (кнопки первыми = classic, оси первыми = advanced),
// число u16-осей, ширину поля кнопок и наличие report ID (prefix_bytes).
// false = дескриптор без input-осей/битый.
bool hid_parse_report_descriptor(const u8* desc, u32 len, HidReportDesc& out);

// Разбор по дескриптору (descriptor-driven) и AUTO по длине отчёта.
// AUTO: len == 19 → classic (3 байта кнопок + 8 осей); len >= 18 →
// advanced-раскладка ТЗ §6.11 (8 осей, кнопки по смещению 16).
// false = nullptr/короткий отчёт; out не меняется.
bool hid_parse_report(const u8* data, u32 len, const HidReportDesc& desc,
                      u64 t_us, u8 seq, StickSample& out);
bool hid_parse_crsf_report(const u8* data, u32 len, u64 t_us, u8 seq,
                          StickSample& out);

// ── A4-21: mapping «логическая ось → канал отчёта» ─────────────────────
//
// Порядок каналов задаёт модель EdgeTX (AETR/TAER/RETA...) или Advanced-
// настройка осей; жёстко предполагать AETR нельзя (A7-12-F04). source_ch[a] =
// индекс StickSample.ch для логической оси a:
//   0 = Roll, 1 = Pitch, 2 = Throttle, 3 = Yaw (индексы CAL_ROLL..CAL_YAW).
// Mapping применяется до калибровки (cal_apply) и до отрисовки UI, чтобы
// мастер захватывал оси уже в логическом порядке. Хранит mapping профиль
// (A5c: source_ch[CAL_AXES] в StickCalibration, CAL_VERSION=2).
constexpr u32 HID_AXIS_SLOTS = 4;

struct HidAxisMap {
    u8 source_ch[HID_AXIS_SLOTS];
};

HidAxisMap hid_axis_map_default();          // {0,1,2,3} = AETR Mode 2
bool hid_axis_map_valid(const HidAxisMap& m);   // индексы < 16, без дублей
// out.ch[a] = in.ch[m.source_ch[a]] для a < 4, остальные каналы копируются.
// Невалидный mapping → out = in, false.
bool hid_axis_map_apply(const HidAxisMap& m, const StickSample& in,
                        StickSample& out);
void hid_set_axis_map(const HidAxisMap& m);  // невалидный игнорируется
const HidAxisMap& hid_axis_map();

// ── A4-20: диагностика сырых отчётов для --radio-probe ────────────────
// Sink не меняет поведение ввода: в игре он не задан.
using HidRawSink = void (*)(const u8* data, u32 len, void* user);

// Установить/снять перехват (nullptr = выключить). Глобальный, один на процесс.
void hid_set_raw_sink(HidRawSink sink, void* user);

// Вызывается бэкендами при получении отчёта (для hid_win/hid_linux/hid_web).
void hid_emit_raw_report(const u8* data, u32 len);

// Объявленная длина input-отчёта открытого устройства (HIDP_CAPS.
// InputReportByteLength), 0 = неизвестна. Заполняет бэкенд при open().
u32 hid_input_report_length();
void hid_set_input_report_length(u32 len);

// ── A4-21: диагностический дамп ────────────────────────────────────────
// Печатает в stderr последний разобранный отчёт (layout/axes/buttons/raw ch)
// и таблицу 16 логических каналов (значение/тип/нажатие) вместе с текущим
// axis mapping. По нему видно, какой канал отчёта приходит от левого стика.
// В игре вызывается клавишей F3 (edge), также доступен пробе/тестам.
void hid_dump_channels();

// ── A4-19: классификация каналов по истории значений ──────────────────
//
// Каждый успешный разбор отчёта обновляет окно истории каналов:
// слоты 0..axis_count-1 — оси отчёта, слоты 8..15 (когда осей меньше) —
// кнопки (EdgeTX: button 0 → CH9, ..., button 7 → CH16). Назначение:
// UI/калибровка отличает стики от тумблеров и кнопок, чтобы тумблеры не
// попадали в оси стиков.

constexpr u32 HID_CHANNELS = 16;   // отслеживается: до 16 осей/кнопок

enum HidChType {
    HID_CH_UNKNOWN = 0,   // ещё не двигался / мало истории
    HID_CH_PROPORTIONAL,  // стик или слайдер: плавный ход между уровнями
    HID_CH_SWITCH_2,      // двухпозиционный тумблер
    HID_CH_SWITCH_3,      // трёхпозиционный тумблер: низ/центр/верх
    HID_CH_MOMENTARY      // кнопка/пружинный тумблер: кратковременно в одном конце
};

struct HidChannelInfo {
    u16 value;             // текущее значение 1000..2000
    u16 min_seen, max_seen; // крайние значения с момента reset
    u8  distinct;          // различимых уровней в окне (корзины 50 us, <= 255)
    HidChType type;
    bool pressed;          // значение на активном конце:
                           //   3-поз.  — оба края активны, центр не нажат;
                           //   2-поз.  — верхний конец считается «включено»;
                           //   momentary — конец, противоположный покою.
                           // EdgeTX momentary при нажатии может быть 1000 или
                           // 2000 (зависит от модели/инверсии) — обе полярности
                           // распознаются, pressed всегда означает «нажат».
};

u32 hid_channel_count();                    // всего слотов = HID_CHANNELS
const HidChannelInfo& hid_channel_info(u32 ch);  // ch >= HID_CHANNELS → пустая запись
void hid_channels_reset();                  // очистить историю и статистику

// ── A4-15/A4-16: список устройств, выбор пульта и hot plug ──────────────

// A4-16: описание найденного пульта для UI и выбора конкретного устройства.
struct HidDeviceInfo {
    u16  vid, pid;
    char product[64];
    char manufacturer[32];
    char serial[32];
    u8   index;          // позиция в стабильно отсортированном списке
};

// A4-16: перечисляет найденные пульты (VID/PID из constants.h) в стабильном
// порядке (vid, pid, manufacturer, product, serial) и нумерует index.
// Возвращает общее число найденных, в out пишется не больше max.
// Без инициализированного менеджера (до hid_hotplug_init) — 0.
u32 hid_enumerate(HidDeviceInfo* out, u32 max);

// A4-16: выбирает пульт по index из hid_enumerate для open(). false = такого
// index нет. Если пульт уже подключён, он переоткроется на следующем poll.
bool hid_select_device(u8 index);

// A4-15: события hot plug. Значения начинаются с 1: 0 = «нет события»,
// поэтому hid_poll_events() возвращает 0, когда очередь событий пуста.
enum HidEventType { HID_EVT_CONNECTED = 1, HID_EVT_DISCONNECTED = 2 };

// A4-15: забирает одно событие подключения/отключения пульта; info
// заполняется описанием устройства (при отключении — последним известным).
// При HID_EVT_CONNECTED пульт уже открыт (hid_hotplug_input), при
// HID_EVT_DISCONNECTED — уже закрыт. Вызывается раз в кадр главным циклом.
u32 hid_poll_events(HidDeviceInfo* info);

bool hid_connected();            // A4-15: пульт найден и открыт
const char* hid_device_name();   // A4-15: имя устройства для UI/HUD

} // namespace fs
