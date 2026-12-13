#pragma once
#include "platform/hid.h"

namespace fs {

// A4-16: максимум устройств в списке пульта (хватает на несколько
// интерфейсов одного устройства и запас).
constexpr u32 HID_DEVICES_MAX = 8;

// A4-15: период резервного пересканирования, если ОС не прислала событие
// (WM_DEVICECHANGE, WebHID connect/disconnect). 500 мс по заданию.
constexpr u64 HID_HOTPLUG_SCAN_US = 500000;

// A4-16: стабильный порядок списка устройств: vid, pid, производитель,
// продукт, серийник. Общий для менеджера и платформенных бэкендов, чтобы
// index из hid_enumerate совпадал с index при открытии устройства.
int hid_device_compare(const HidDeviceInfo& a, const HidDeviceInfo& b);

// Стабильная сортировка (вставками, n ≤ HID_DEVICES_MAX) и назначение
// index = позиция в отсортированном списке.
void hid_devices_sort(HidDeviceInfo* list, u32 n);

// A4-16: платформенный бэкенд перечисления/открытия пульта.
// Реализации: hid_win.cpp (SetupAPI), hid_linux.cpp (/dev/hidraw*),
// hid_web.cpp (WebHID через JS); тесты подставляют фейк.
class IHidBackend {
public:
    virtual ~IHidBackend() = default;

    // Заполняет до max записей; возвращает общее число найденных.
    virtual u32 enumerate(HidDeviceInfo* out, u32 max) = 0;

    // Создаёт (но не открывает) IHid для index из enumerate; nullptr при ошибке.
    virtual IHid* open(u8 index) = 0;

    // A4-15: true = ОС/JS сообщили об изменении, пересканировать немедленно
    // (не ждать HID_HOTPLUG_SCAN_US). Флаг сбрасывается при чтении.
    virtual bool rescan_requested() { return false; }

    // A4-15: освобождение платформенных ресурсов (окно уведомлений и т.п.).
    virtual void shutdown() {}
};

// Платформенный бэкенд-синглтон.
IHidBackend* hid_platform_backend();

// A4-15: состояние hot plug поверх бэкенда. Владеет открытым IHid пульта:
// connect → open, disconnect → close/delete, замена устройства → оба события.
class HidHotplug {
public:
    explicit HidHotplug(IHidBackend* backend);
    ~HidHotplug();

    // Опрашивает событие ОС или раз в HID_HOTPLUG_SCAN_US сверяет список
    // устройств. Возвращает HidEventType (0 = нет события), info заполняется.
    u32 poll(u64 now_us, HidDeviceInfo* info);

    // Текущий список: стабильно отсортирован, index = позиция.
    u32 enumerate(HidDeviceInfo* out, u32 max);

    // Выбор пульта по index; false = index вне текущего списка. Текущее
    // устройство переоткроется на следующем poll (событие придёт в цикл).
    bool select(u8 index);

    u8 selected() const { return selected_; }
    IHid* current() const { return current_; }
    bool connected() const { return current_ != nullptr; }
    const char* device_name() const;

private:
    struct Event {
        u32 type;
        HidDeviceInfo info;
    };

    void rescan();
    bool ensure_open();   // true = устройство было открыто этим вызовом
    void close_current();
    void push_event(u32 type, const HidDeviceInfo& info);
    bool pop_event(Event& out);

    IHidBackend* backend_;
    IHid* current_;
    u8 selected_;
    u32 count_;
    bool present_;
    bool scanned_;
    bool force_scan_;
    u64 last_scan_us_;
    HidDeviceInfo last_info_;
    Event events_[4];
    u32 head_, tail_;
};

// Глобальный менеджер для API hid.h; инициализирует главный цикл.
void hid_hotplug_init();
void hid_hotplug_shutdown();

// A4-15: открытый пульт, которым владеет менеджер (nullptr = нет пульта).
IHid* hid_hotplug_input();

} // namespace fs
