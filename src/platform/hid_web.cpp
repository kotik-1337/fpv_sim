#include "platform/hid.h"

#ifdef __EMSCRIPTEN__

#include "platform/input_queue.h"
#include "core/constants.h"
#include "core/timer.h"
#include <emscripten/emscripten.h>

// A4-03: WebHID-мост (ТЗ §6.11). Направление JS → C делается экспортом
// EMSCRIPTEN_KEEPALIVE (EM_JS умеет только C → JS): inputreport в web/shell.html
// копирует отчёт в статический буфер и вызывает fs_hid_push(), который кладёт
// StickSample в SPSC-очередь. Главный цикл забирает оттуда popNearest().
namespace {

unsigned char g_web_report[fs::HID_REPORT_SIZE];
fs::InputQueue<64> g_web_q;
fs::u8 g_web_seq = 0;

} // namespace

extern "C" {

// Буфер отчёта: JS пишет в wasm-память без malloc.
EMSCRIPTEN_KEEPALIVE unsigned char* fs_hid_buffer() { return g_web_report; }

// t_us — event.timeStamp * 1000: та же шкала performance.now, что у
// timer_now_us() (emscripten_get_now), поэтому popNearest сравнивает корректно.
EMSCRIPTEN_KEEPALIVE void fs_hid_push(double t_us, int len) {
    if (len <= 0) return;
    fs::StickSample s{};
    if (fs::hid_parse_crsf_report(g_web_report, static_cast<fs::u32>(len),
                                 static_cast<fs::u64>(t_us), ++g_web_seq, s)) {
        g_web_q.push(s);
    }
}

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

} // namespace

IHid* hid_create_web() { return new WebHid(); }

} // namespace fs

#endif // __EMSCRIPTEN__
