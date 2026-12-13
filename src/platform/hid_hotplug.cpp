#include "platform/hid_hotplug.h"
#include "core/timer.h"

#include <cstring>

namespace fs {

namespace {

// Одно и то же физическое устройство? index не сравниваем: он меняется от
// появления соседних устройств, а открытый handle при этом остаётся валиден.
bool device_same(const HidDeviceInfo& a, const HidDeviceInfo& b) {
    return a.vid == b.vid && a.pid == b.pid &&
           std::strcmp(a.product, b.product) == 0 &&
           std::strcmp(a.manufacturer, b.manufacturer) == 0 &&
           std::strcmp(a.serial, b.serial) == 0;
}

HidHotplug* g_manager = nullptr;

} // namespace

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

HidHotplug::HidHotplug(IHidBackend* backend)
    : backend_(backend), current_(nullptr), selected_(0), count_(0),
      present_(false), scanned_(false), force_scan_(false), last_scan_us_(0),
      head_(0), tail_(0) {
    last_info_ = HidDeviceInfo{};
    for (u32 i = 0; i < 4; ++i) {
        events_[i].type = 0;
        events_[i].info = HidDeviceInfo{};
    }
}

HidHotplug::~HidHotplug() {
    close_current();
    if (backend_) backend_->shutdown();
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
    // A6-21-2: enumerate может вернуть больше HID_DEVICES_MAX, но бэкенд
    // открывает только index из заполненного среза — такой выбор отклоняем.
    if (index >= n || index >= HID_DEVICES_MAX) return false;
    selected_ = index;
    // Не закрываем устройство здесь: цикл ещё держит указатель до
    // следующего poll. Следующий poll переоткроет выбранный пульт.
    force_scan_ = true;
    return true;
}

u32 HidHotplug::poll(u64 now_us, HidDeviceInfo* info) {
    if (info) *info = HidDeviceInfo{};
    if (!backend_) return 0;
    const bool due = !scanned_ || force_scan_ ||
                     now_us - last_scan_us_ >= HID_HOTPLUG_SCAN_US ||
                     backend_->rescan_requested();
    if (due) {
        force_scan_ = false;
        scanned_ = true;
        last_scan_us_ = now_us;
        rescan();
    }
    Event ev;
    if (!pop_event(ev)) return 0;
    if (info) *info = ev.info;
    return ev.type;
}

const char* HidHotplug::device_name() const {
    if (last_info_.product[0]) return last_info_.product;
    return present_ ? "hid device" : "no radio";
}

void HidHotplug::rescan() {
    HidDeviceInfo list[HID_DEVICES_MAX];
    const u32 n = backend_->enumerate(list, HID_DEVICES_MAX);
    const u32 filled = n < HID_DEVICES_MAX ? n : HID_DEVICES_MAX;
    hid_devices_sort(list, filled);
    count_ = n;

    // A6-21-1: выбранное устройство могло исчезнуть или срез сузился.
    // Клампим selection к заполненному срезу: иначе ensure_open передавал бы
    // в open несуществующий index, и пульт молча не переоткрывался бы.
    if (selected_ >= filled) selected_ = filled ? static_cast<u8>(filled - 1) : 0;

    HidDeviceInfo info = HidDeviceInfo{};
    if (filled) info = list[selected_];
    const bool now_present = filled > 0;

    if (now_present && !present_) {
        present_ = true;
        last_info_ = info;
        // A6-21-3: CONNECTED только после успешного open (обещание hid.h:
        // к моменту события пульт уже открыт).
        if (ensure_open()) push_event(HID_EVT_CONNECTED, info);
    } else if (!now_present && present_) {
        present_ = false;
        push_event(HID_EVT_DISCONNECTED, last_info_);
        close_current();
        last_info_ = HidDeviceInfo{};
    } else if (now_present && !device_same(info, last_info_)) {
        // На том же месте другой пульт: сначала отключение, потом подключение.
        push_event(HID_EVT_DISCONNECTED, last_info_);
        close_current();
        last_info_ = info;
        if (ensure_open()) push_event(HID_EVT_CONNECTED, info);
    } else if (now_present) {
        last_info_ = info;
        // A6-21-3: повтор после неудачного open. Успех обязан породить
        // CONNECTED: главный цикл обновляет состояние ввода только по событию.
        if (ensure_open()) push_event(HID_EVT_CONNECTED, info);
    }
}

bool HidHotplug::ensure_open() {
    if (current_ || count_ == 0 || !backend_) return false;
    // Открываем только index из заполненного среза enumerate.
    if (selected_ >= HID_DEVICES_MAX) return false;
    IHid* h = backend_->open(selected_);
    if (!h) return false;
    if (!h->open()) {
        delete h;
        return false;
    }
    current_ = h;
    return true;
}

void HidHotplug::close_current() {
    if (!current_) return;
    current_->close();
    delete current_;
    current_ = nullptr;
}

void HidHotplug::push_event(u32 type, const HidDeviceInfo& info) {
    const u32 next = (tail_ + 1) & 3u;
    if (next == head_) head_ = (head_ + 1) & 3u;   // переполнение: старейшее теряется
    events_[tail_].type = type;
    events_[tail_].info = info;
    tail_ = next;
}

bool HidHotplug::pop_event(Event& out) {
    if (head_ == tail_) return false;
    out = events_[head_];
    head_ = (head_ + 1) & 3u;
    return true;
}

void hid_hotplug_init() {
    if (g_manager) return;
    g_manager = new HidHotplug(hid_platform_backend());
}

void hid_hotplug_shutdown() {
    delete g_manager;
    g_manager = nullptr;
}

IHid* hid_hotplug_input() { return g_manager ? g_manager->current() : nullptr; }

u32 hid_enumerate(HidDeviceInfo* out, u32 max) {
    if (!g_manager) return 0;
    return g_manager->enumerate(out, max);
}

bool hid_select_device(u8 index) {
    return g_manager ? g_manager->select(index) : false;
}

u32 hid_poll_events(HidDeviceInfo* info) {
    if (info) *info = HidDeviceInfo{};
    if (!g_manager) return 0;
    return g_manager->poll(timer_now_us(), info);
}

bool hid_connected() { return g_manager && g_manager->connected(); }

const char* hid_device_name() {
    return g_manager ? g_manager->device_name() : "no radio";
}

} // namespace fs
