#include "platform/hid_hotplug.h"

#include <cstring>

namespace fs {

int hid_device_compare(const HidDeviceInfo& a, const HidDeviceInfo& b) {
    if (a.vid != b.vid) return a.vid < b.vid ? -1 : 1;
    if (a.pid != b.pid) return a.pid < b.pid ? -1 : 1;
    int c = std::strcmp(a.manufacturer, b.manufacturer);
    if (c != 0) return c;
    c = std::strcmp(a.product, b.product);
    if (c != 0) return c;
    return std::strcmp(a.serial, b.serial);
}

void hid_devices_sort(HidDeviceInfo* list, u32 n) {
    if (!list) return;
    // Устойчивая сортировка вставками: n ≤ HID_DEVICES_MAX, порядок равных
    // элементов сохраняется, поэтому backend и менеджер видят один индекс.
    for (u32 i = 1; i < n; ++i) {
        const HidDeviceInfo key = list[i];
        u32 j = i;
        while (j > 0 && hid_device_compare(list[j - 1], key) > 0) {
            list[j] = list[j - 1];
            --j;
        }
        list[j] = key;
    }
    for (u32 i = 0; i < n; ++i) list[i].index = static_cast<u8>(i);
}

u32 HidHotplug::enumerate(HidDeviceInfo* out, u32 max) {
    if (!backend_) return 0;
    // Бэкенд может найти больше, чем HID_DEVICES_MAX; сортируем полный
    // срез, иначе при max < n обрезались бы несортированные записи.
    HidDeviceInfo all[HID_DEVICES_MAX];
    const u32 n = backend_->enumerate(all, HID_DEVICES_MAX);
    const u32 filled = n < HID_DEVICES_MAX ? n : HID_DEVICES_MAX;
    hid_devices_sort(all, filled);
    if (out) {
        for (u32 i = 0; i < filled && i < max; ++i) out[i] = all[i];
    }
    return n;
}

bool HidHotplug::select(u8 index) {
    HidDeviceInfo tmp[HID_DEVICES_MAX];
    const u32 n = enumerate(tmp, HID_DEVICES_MAX);
    if (index >= n) return false;
    selected_ = index;
    return true;
}

namespace {

HidHotplug* g_manager = nullptr;

} // namespace

void hid_hotplug_init() {
    if (g_manager) return;
    g_manager = new HidHotplug(hid_platform_backend());
}

void hid_hotplug_shutdown() {
    delete g_manager;
    g_manager = nullptr;
}

u32 hid_enumerate(HidDeviceInfo* out, u32 max) {
    if (!g_manager) return 0;
    return g_manager->enumerate(out, max);
}

bool hid_select_device(u8 index) {
    return g_manager ? g_manager->select(index) : false;
}

} // namespace fs
