#include "platform/hid.h"

#ifdef __EMSCRIPTEN__

#include "platform/hid_hotplug.h"
#include "platform/input_queue.h"
#include "core/constants.h"
#include "core/timer.h"
#include <emscripten/emscripten.h>
#include <cstring>

// A4-03: WebHID-мост (ТЗ §6.11). Направление JS → C делается экспортом
// EMSCRIPTEN_KEEPALIVE (EM_JS умеет только C → JS): inputreport в web/shell.html
// копирует отчёт в статический буфер и вызывает fs_hid_push(), который кладёт
// StickSample в SPSC-очередь. Главный цикл забирает оттуда popNearest().
//
// A4-16: список устройств тоже приходит из JS. shell.html держит массив
// подключённых WebHID-устройств и на каждое изменение заполняет таблицу
// через fs_hid_devices_clear/fs_hid_device + fs_hid_rescan.
namespace {

unsigned char g_web_report[fs::HID_REPORT_SIZE];
fs::InputQueue<64> g_web_q;
fs::u8 g_web_seq = 0;

fs::HidDeviceInfo g_web_devices[fs::HID_DEVICES_MAX];
fs::u32 g_web_device_count = 0;
unsigned char g_web_str[192];   // строки устройства из JS: product/mfg/serial
bool g_web_rescan = true;       // первый poll должен увидеть список

void copy_scratch(char* dst, fs::u32 cap, fs::u32 off, int len) {
    if (cap == 0) return;
    fs::u32 n = len > 0 ? static_cast<fs::u32>(len) : 0;
    if (n > cap - 1) n = cap - 1;
    if (off >= sizeof(g_web_str)) n = 0;
    else if (off + n > sizeof(g_web_str)) n = sizeof(g_web_str) - off;
    std::memcpy(dst, g_web_str + off, n);
    dst[n] = 0;
}

} // namespace

extern "C" {

// Буфер отчёта: JS пишет в wasm-память без malloc.
EMSCRIPTEN_KEEPALIVE unsigned char* fs_hid_buffer() { return g_web_report; }

// t_us — event.timeStamp * 1000: та же шкала performance.now, что у
// timer_now_us() (emscripten_get_now), поэтому popNearest сравнивает корректно.
// A4-21: shell.html передаёт раскладку из WebHID collections (layout,
// axis_count, button_bytes); 0 = неизвестна → AUTO по длине отчёта.
// WebHID отдаёт event.data без report ID, поэтому prefix_bytes = 0.
EMSCRIPTEN_KEEPALIVE void fs_hid_push(double t_us, int len, int layout,
                                     int axis_count, int button_bytes) {
    if (len <= 0) return;
    // A4-20: сырой отчёт для --radio-probe (sink в игре не задан).
    fs::hid_emit_raw_report(g_web_report, static_cast<fs::u32>(len));
    fs::HidReportDesc desc = fs::hid_report_desc_default();
    if (layout == fs::HID_LAYOUT_CLASSIC || layout == fs::HID_LAYOUT_ADVANCED) {
        desc.layout = static_cast<fs::u8>(layout);
        desc.axis_count = static_cast<fs::u8>(axis_count);
        desc.button_bytes = static_cast<fs::u8>(button_bytes);
    }
    fs::StickSample s{};
    if (fs::hid_parse_report(g_web_report, static_cast<fs::u32>(len), desc,
                             static_cast<fs::u64>(t_us), ++g_web_seq, s)) {
        g_web_q.push(s);
    }
}

// A4-16: буфер строк для fs_hid_device (product 0..63, mfg 64..95, serial 96..127).
EMSCRIPTEN_KEEPALIVE unsigned char* fs_hid_scratch() { return g_web_str; }

EMSCRIPTEN_KEEPALIVE void fs_hid_devices_clear() { g_web_device_count = 0; }

EMSCRIPTEN_KEEPALIVE void fs_hid_device(int index, int vid, int pid,
                                       int product_len, int manufacturer_len,
                                       int serial_len) {
    if (index < 0 || index >= static_cast<int>(fs::HID_DEVICES_MAX)) return;
    fs::HidDeviceInfo& d = g_web_devices[index];
    std::memset(&d, 0, sizeof(d));
    d.vid = static_cast<fs::u16>(vid);
    d.pid = static_cast<fs::u16>(pid);
    copy_scratch(d.product, sizeof(d.product), 0, product_len);
    copy_scratch(d.manufacturer, sizeof(d.manufacturer), 64, manufacturer_len);
    copy_scratch(d.serial, sizeof(d.serial), 96, serial_len);
    if (static_cast<fs::u32>(index) + 1 > g_web_device_count)
        g_web_device_count = static_cast<fs::u32>(index) + 1;
}

// Список изменился (connect/disconnect или getDevices): пересканировать сразу.
EMSCRIPTEN_KEEPALIVE void fs_hid_rescan() { g_web_rescan = true; }

} // extern "C"

namespace fs {
namespace {

// WebHID-пульт с внутренней цепочкой fallback: WebHID → SDL Gamepad →
// клавиатурный эмулятор. Страница даёт кнопку «Подключить пульт» по жесту.
class WebHid final : public IHid {
public:
    WebHid() : pad_(nullptr), emu_(nullptr) {}
    ~WebHid() override {
        delete pad_;
        delete emu_;
    }

    bool open() override {
        pad_ = hid_create_fallback();
        if (pad_ && !pad_->open()) {
            delete pad_;
            pad_ = nullptr;
        }
        emu_ = hid_create_emulator();
        if (emu_) emu_->open();
        return true;   // жест подключения WebHID всегда доступен на странице
    }

    void close() override {
        if (pad_) { pad_->close(); delete pad_; pad_ = nullptr; }
        if (emu_) { emu_->close(); delete emu_; emu_ = nullptr; }
    }

    bool poll(StickSample& out) override {
        if (g_web_q.popNearest(timer_now_us(), out)) return true;
        if (pad_ && pad_->poll(out)) return true;
        return emu_ ? emu_->poll(out) : false;
    }

    const char* name() const override {
        return pad_ ? "webhid+gamepad 1209:4F54" : "webhid 1209:4F54";
    }

private:
    IHid* pad_;
    IHid* emu_;
};

// A4-16: платформенный бэкенд пульта для HidHotplug (список из JS).
class WebBackend final : public IHidBackend {
public:
    u32 enumerate(HidDeviceInfo* out, u32 max) override {
        u32 w = 0;
        for (u32 i = 0; i < g_web_device_count && w < max; ++i)
            out[w++] = g_web_devices[i];
        return g_web_device_count;
    }
    IHid* open(u8 index) override {
        (void)index;
        return hid_create_web();   // очередь WebHID + внутренний fallback
    }
    bool rescan_requested() override {
        const bool r = g_web_rescan;
        g_web_rescan = false;
        return r;
    }
};

} // namespace

IHidBackend* hid_platform_backend() {
    static WebBackend backend;
    return &backend;
}

IHid* hid_create_web() { return new WebHid(); }

} // namespace fs

#endif // __EMSCRIPTEN__
