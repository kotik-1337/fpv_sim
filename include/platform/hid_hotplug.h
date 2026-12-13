#pragma once
#include "platform/hid.h"

namespace fs {

// A4-16: максимум устройств в списке пульта (хватает на несколько
// интерфейсов одного устройства и запас).
constexpr u32 HID_DEVICES_MAX = 8;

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
};

// Платформенный бэкенд-синглтон.
IHidBackend* hid_platform_backend();

// A4-16: список устройств и выбор конкретного пульта. Владелец открытого
// IHid пока не менеджер: hot plug-состояние добавляет A4-15.
class HidHotplug {
public:
    explicit HidHotplug(IHidBackend* backend) : backend_(backend), selected_(0) {}

    // Текущий список: стабильно отсортирован, index = позиция.
    u32 enumerate(HidDeviceInfo* out, u32 max);

    // Выбор пульта по index; false = index вне текущего списка.
    bool select(u8 index);

    u8 selected() const { return selected_; }

private:
    IHidBackend* backend_;
    u8 selected_;
};

// Глобальный менеджер для API hid.h; инициализирует главный цикл.
void hid_hotplug_init();
void hid_hotplug_shutdown();

} // namespace fs
