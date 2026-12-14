#pragma once
#include "core/types.h"

namespace fs {

struct StickSample {
    u64  t_us;                 // монотонная метка времени
    i16  ch[8];                // Raw каналы 1000..2000 (как EdgeTX)
    u16  buttons;
    u8   seq;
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

// A4-09: разбор 64-байтного input report (ТЗ §6.11). Экспортируется для тестов,
// реальное устройство не требуется. Формат:
//   [0..15]  8 × u16 LE — сырые каналы CH1..CH8 (центр 2048, инверсия value = 2048 - raw)
//   [16..17] u16 LE — кнопки
//   [18..63] зарезервировано
// Порядок каналов CRSF/EdgeTX classic: CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw.
bool hid_parse_crsf_report(const u8* data, u32 len, u64 t_us, u8 seq, StickSample& out);

// ── A4-20: диагностика сырых отчётов для --radio-probe ────────────────
// Ресерч A7-12 подозревает неверный layout (3 байта кнопок + 8×u16 осей,
// центр 11-битных осей 1024 вместо 2048). Проба пишет в лог реальные байты,
// поэтому бэкенды отдают сырой отчёт через этот перехват до разбора.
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
