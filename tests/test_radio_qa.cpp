// A6-21: независимые QA-тесты радиоканала (реальный пульт, калибровка, гейт).
//
// Цель — не повторить авторские test_hid/test_ui/test_calibration/
// test_radio_calibration, а проверить краевые случаи:
//   1. hot plug: переполнение списка, несуществующий/устаревший index,
//      отключение во время калибровки, отказ open, кольцо событий, утечки;
//   2. гейт ввода: без калибровки реальный пульт не управляет (нейтраль
//      Mode 2), после калибровки применяется cal_apply; эмулятор и replay
//      не гейтятся;
//   3. калибровка: NaN/Inf, min==max, инверсия каждой оси, граница deadband,
//      газ отдельно, асимметричные endpoints, инварианты диапазонов;
//   4. персистентность: нет файла, битая версия, обрезанный blob,
//      NaN-подобный payload, round-trip, reset, границы пути.
//
// Гейт реального пульта живёт в анонимном namespace src/sim/loop.cpp и
// публичного шва не имеет. Чтобы проверять именно отгруженную ветку, а не
// копию логики, этот TU компилируется в тест через include под namespace
// fs::fs: символы получают внутреннее связывание и не конфликтуют с loop.o.
#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "ui/calibration.h"
#include "ui/radio.h"
#include "config/radio_calibration.h"
#include "config/drone_profile.h"

// Зависимости src/sim/loop.cpp пре-включаются в глобальном namespace,
// чтобы include ниже не вкладывал чужие заголовки в namespace fs.
#include "sim/loop.h"
#include "sim/stepper.h"
#include "sim/replay.h"
#include "core/platform.h"
#include "core/timer.h"
#include "core/constants.h"
#include "core/math.h"
#include "platform/input_queue.h"
#include "platform/mouse.h"
#include "fc/fc_api.h"
#include "physics/physics.h"
#include "physics/collision.h"
#include "world/track.h"
#include "world/world_gen.h"
#include "world/loc_dsl.h"
#include "world/world_bake.h"
#include "world/terrain.h"
#include "render/scene.h"
#include "render/camera.h"
#include "render/gfx.h"
#include "render/hud.h"
#include "ui/ui.h"
#include "sim/autotune.h"
#include "audio/synth.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <limits>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#endif

namespace fs {
#include "../src/sim/loop.cpp"
}

// Точечные using-декларации вместо using namespace: директива внесла бы
// вложенный fs::fs в глобальную область и сделала бы `fs::` неоднозначным.
using fs::u8;
using fs::u16;
using fs::u32;
using fs::u64;
using fs::i16;
using fs::i32;
using fs::f32;

static int failures = 0;

#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

#define CHECK_NEAR(expr, expect, eps) do { \
    const f32 _got = (expr); const f32 _exp = (expect); \
    if (!(std::fabs(_got - _exp) <= (eps))) { \
        std::printf("FAIL %s:%d: %s ~= %s (%.6f vs %.6f)\n", __FILE__, __LINE__, \
                    #expr, #expect, static_cast<double>(_got), static_cast<double>(_exp)); \
        ++failures; } } while (0)

// ── Общие хелперы ──────────────────────────────────────────────────────

static fs::StickSample sample4(i16 roll, i16 pitch, i16 thr, i16 yaw) {
    fs::StickSample s{};
    s.ch[fs::CAL_ROLL] = roll;
    s.ch[fs::CAL_PITCH] = pitch;
    s.ch[fs::CAL_THROTTLE] = thr;
    s.ch[fs::CAL_YAW] = yaw;
    for (u32 i = fs::CAL_AXES; i < 8; ++i) s.ch[i] = 1500;
    return s;
}

static fs::StickSample neutral_sample() { return sample4(1500, 1500, 1000, 1500); }

static bool finite_range(f32 v, f32 lo, f32 hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

// ── 1. CRSF-разбор: краевые длины и инварианты raw → us ───────────────

static void put_u16le(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>(v >> 8);
}

static void test_crsf_min_len_and_guards() {
    u8 rep[18];
    std::memset(rep, 0, sizeof(rep));
    for (u32 i = 0; i < 8; ++i) put_u16le(rep + i * 2, 1024);   // центр оси
    put_u16le(rep + 16, 0xFFFF);

    fs::StickSample s{};
    s.ch[0] = 1234;   // маркер: отказ не должен трогать out
    CHECK(!fs::hid_parse_crsf_report(nullptr, 18, 0, 0, s));
    CHECK(s.ch[0] == 1234);
    CHECK(!fs::hid_parse_crsf_report(rep, 17, 0, 0, s));   // на 1 байт короче минимума
    CHECK(s.ch[0] == 1234);
    CHECK(fs::hid_parse_crsf_report(rep, 18, 777, 42, s)); // ровно минимум
    CHECK(s.t_us == 777);
    CHECK(s.seq == 42);
    CHECK(s.buttons == 0xFFFF);
    for (u32 i = 0; i < 8; ++i) CHECK(s.ch[i] == 1500);    // центр 1024 → 1500
}

static void test_crsf_raw_invariants() {
    u8 rep[64];
    fs::StickSample s{};
    i16 prev = 999;
    // Полный 16-битный raw: выход всегда в 1000..2000 и не убывает с raw.
    // (A4-19/A7-12-F01: центр оси EdgeTX = 1024, а не 2048.)
    for (u32 raw = 0; raw <= 0xFFFFu; ++raw) {
        std::memset(rep, 0, sizeof(rep));
        put_u16le(rep, static_cast<u16>(raw));
        CHECK(fs::hid_parse_crsf_report(rep, 64, 0, 0, s));
        CHECK(s.ch[0] >= 1000 && s.ch[0] <= 2000);
        CHECK(s.ch[0] >= prev);
        prev = s.ch[0];
    }
    // Опорные точки: 0 → min, 1024 → центр, 2048 → max, клипы.
    std::memset(rep, 0, sizeof(rep));
    put_u16le(rep, 1024);
    put_u16le(rep + 2, 0);
    put_u16le(rep + 4, 2048);
    put_u16le(rep + 6, 2047);
    put_u16le(rep + 8, 4095);
    CHECK(fs::hid_parse_crsf_report(rep, 64, 0, 0, s));
    CHECK(s.ch[0] == 1500);
    CHECK(s.ch[1] == 1000);
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1999);
    CHECK(s.ch[4] == 2000);
}

// ── 2. Hot plug: фейковый бэкенд без реального пульта ─────────────────

namespace hid_fake {

class FakeRadio final : public fs::IHid {
public:
    FakeRadio(u32& live, u32& opens, u32& closes)
        : live_(live), opens_(opens), closes_(closes), opened_(false) { ++live_; }
    ~FakeRadio() override { close(); --live_; }
    bool open() override { opened_ = true; ++opens_; return true; }
    void close() override {
        if (opened_) { opened_ = false; ++closes_; }
    }
    bool poll(fs::StickSample& out) override { out = neutral_sample(); return true; }
    const char* name() const override { return "fake-radio"; }
private:
    u32& live_;
    u32& opens_;
    u32& closes_;
    bool opened_;
};

class FakeBackend final : public fs::IHidBackend {
public:
    static constexpr u32 CAP = 16;
    fs::HidDeviceInfo devices[CAP];
    u32 count = 0;
    bool hint = false;
    bool fail_open = false;
    u32 live = 0, opens = 0, closes = 0;
    u32 open_calls = 0;
    u32 last_open_index = 0xFFFFFFFFu;

    u32 enumerate(fs::HidDeviceInfo* out, u32 max) override {
        for (u32 i = 0; i < count && i < max; ++i) out[i] = devices[i];
        return count;
    }
    fs::IHid* open(u8 index) override {
        ++open_calls;
        last_open_index = index;
        // Реальный бэкенд (hid_win.cpp: open_index) открывает только index из
        // заполненного среза enumerate, т.е. < HID_DEVICES_MAX и < count.
        if (fail_open || index >= count || index >= fs::HID_DEVICES_MAX) return nullptr;
        return new FakeRadio(live, opens, closes);
    }
    bool rescan_requested() override {
        const bool h = hint;
        hint = false;
        return h;
    }

    void add(const char* product, const char* serial = "") {
        if (count >= CAP) return;
        fs::HidDeviceInfo& d = devices[count++];
        std::memset(&d, 0, sizeof(d));
        d.vid = 0x1209;
        d.pid = 0x4F54;
        std::snprintf(d.product, sizeof(d.product), "%s", product);
        std::snprintf(d.manufacturer, sizeof(d.manufacturer), "RadioMaster");
        std::snprintf(d.serial, sizeof(d.serial), "%s", serial);
    }
    void remove(u32 index) {
        if (index >= count) return;
        for (u32 i = index; i + 1 < count; ++i) devices[i] = devices[i + 1];
        --count;
    }
    void clear() { count = 0; }
};

} // namespace hid_fake

using hid_fake::FakeBackend;

// Выбор несуществующего/устаревшего index: несуществующий отклоняется,
// после исчезновения выбранного устройства менеджер обязан остаться в
// безопасном состоянии (ровно один живой handle или ни одного).
static void test_hotplug_selected_index_stale() {
    FakeBackend b;
    fs::HidHotplug hp(&b);
    fs::HidDeviceInfo info{};
    b.add("Alpha", "S1");
    b.add("Bravo", "S2");
    CHECK(hp.poll(0, &info) == fs::HID_EVT_CONNECTED);
    CHECK(b.last_open_index == 0);
    CHECK(hp.select(1));
    CHECK(hp.poll(600000, &info) == fs::HID_EVT_DISCONNECTED);
    CHECK(hp.poll(600000, &info) == fs::HID_EVT_CONNECTED);
    CHECK(b.last_open_index == 1);
    CHECK(hp.connected());
    CHECK(b.live == 1 && b.opens == 2 && b.closes == 1);

    // Bravo выключили, Alpha остался: selected_ всё ещё 1.
    b.remove(1);
    CHECK(hp.poll(1200000, &info) == fs::HID_EVT_DISCONNECTED);
    CHECK(hp.poll(1200000, &info) == fs::HID_EVT_CONNECTED);
    std::printf("  hotplug stale index: selected=%u devices=%u connected=%d last_open=%u\n",
                static_cast<unsigned>(hp.selected()), static_cast<unsigned>(b.count),
                hp.connected() ? 1 : 0, static_cast<unsigned>(b.last_open_index));
    // A6-21-1: selection клампится к заполненному срезу, пульт переоткрыт.
    CHECK(hp.selected() == 0);
    CHECK(b.last_open_index == 0);
    CHECK(hp.connected());
    // Инварианты, верные при любом фиксе: нет утечки и висячего handle.
    CHECK(b.live <= 1);
    CHECK((hp.current() == nullptr) == (b.live == 0));

    // Явный выбор доступного index восстанавливает ввод.
    CHECK(hp.select(0));
    CHECK(hp.poll(1800000, &info) == 0);
    CHECK(hp.connected());
    CHECK(b.live == 1);
}

// Переполнение списка устройств: enumerate нумерует полный срез, а open
// ограничен HID_DEVICES_MAX. Проверяем безопасность и восстановление.
static void test_hotplug_device_list_overflow() {
    FakeBackend b;
    fs::HidHotplug hp(&b);
    for (u32 i = 0; i < 12; ++i) {
        char name[8];
        std::snprintf(name, sizeof(name), "D%02u", static_cast<unsigned>(i));
        b.add(name);
    }
    fs::HidDeviceInfo list[fs::HID_DEVICES_MAX];
    CHECK(hp.enumerate(list, fs::HID_DEVICES_MAX) == 12);   // всего найдено 12
    CHECK(hp.enumerate(nullptr, 0) == 12);                  // запись не нужна
    for (u32 i = 0; i < fs::HID_DEVICES_MAX; ++i) {
        CHECK(list[i].index == i);
        if (i > 0) CHECK(fs::hid_device_compare(list[i - 1], list[i]) <= 0);
    }

    fs::HidDeviceInfo info{};
    CHECK(hp.poll(0, &info) == fs::HID_EVT_CONNECTED);
    CHECK(hp.connected());
    // index 9 «существует» по счётчику enumerate (12), но открыть его нельзя:
    // бэкенд заполняет максимум HID_DEVICES_MAX записей.
    const bool sel9 = hp.select(9);
    CHECK(!sel9);   // A6-21-2: выбор вне заполненного среза отклоняется
    CHECK(hp.selected() == 0);
    // Убираем все устройства и возвращаем 12: selection остаётся на валидном
    // index 0, ensure_open не пытается открыть несуществующий index 9.
    b.clear();
    CHECK(hp.poll(600000, &info) == fs::HID_EVT_DISCONNECTED);
    for (u32 i = 0; i < 12; ++i) {
        char name[8];
        std::snprintf(name, sizeof(name), "D%02u", static_cast<unsigned>(i));
        b.add(name);
    }
    CHECK(hp.poll(1200000, &info) == fs::HID_EVT_CONNECTED);
    std::printf("  hotplug overflow: select(9)=%d selected=%u last_open=%u connected=%d\n",
                sel9 ? 1 : 0, static_cast<unsigned>(hp.selected()),
                static_cast<unsigned>(b.last_open_index), hp.connected() ? 1 : 0);
    CHECK(b.live <= 1);
    CHECK((hp.current() == nullptr) == (b.live == 0));
    // Явный выбор доступного index восстанавливает ввод.
    CHECK(hp.select(0));
    CHECK(hp.poll(1800000, &info) == 0);
    CHECK(hp.connected());
    CHECK(b.live == 1);
}

// Отказ open: CONNECTED не отправляется, пока пульт не открыт; успешный
// повторный open порождает событие (по нему цикл обновляет состояние).
static void test_hotplug_open_failure_retry() {
    FakeBackend b;
    fs::HidHotplug hp(&b);
    fs::HidDeviceInfo info{};
    b.add("Pocket", "S1");
    b.fail_open = true;
    // A6-21-3: open не удался → ни события, ни открытого handle (контракт
    // hid.h: при HID_EVT_CONNECTED пульт уже открыт).
    CHECK(hp.poll(0, &info) == 0);
    CHECK(!hp.connected());
    CHECK(b.live == 0);

    b.fail_open = false;
    CHECK(hp.poll(600000, &info) == fs::HID_EVT_CONNECTED);   // повтор удался
    std::printf("  hotplug open failure: retry event=CONNECTED connected=%d opens=%u\n",
                hp.connected() ? 1 : 0, static_cast<unsigned>(b.opens));
    CHECK(hp.connected());
    CHECK(b.live == 1 && b.opens == 1);
    CHECK(b.open_calls == 2);
    // Устройство уже открыто: следующий скан не переоткрывает и не шумит.
    CHECK(hp.poll(1200000, &info) == 0);
    CHECK(b.opens == 1);
}

// Кольцо событий (4 слота, ёмкость 3): серия замен не теряет последнее
// событие и не оставляет мусора в очереди.
static void test_hotplug_event_ring_overflow() {
    FakeBackend b;
    fs::HidHotplug hp(&b);
    fs::HidDeviceInfo info{};
    b.add("P0");
    CHECK(hp.poll(0, &info) == fs::HID_EVT_CONNECTED);

    u64 now = 1000000;
    for (u32 i = 1; i <= 5; ++i) {
        b.remove(0);
        char name[8];
        std::snprintf(name, sizeof(name), "P%u", static_cast<unsigned>(i));
        b.add(name);
        const u32 ev = hp.poll(now, &info);
        CHECK(ev == fs::HID_EVT_CONNECTED || ev == fs::HID_EVT_DISCONNECTED);
        now += 600000;   // следующий перескан: кольцо переполняется
    }
    // Дочитываем очередь: последнее событие всегда самое новое.
    u32 drained = 0;
    u32 last_type = 0;
    fs::HidDeviceInfo last_info{};
    while (true) {
        fs::HidDeviceInfo cur{};
        const u32 ev = hp.poll(now, &cur);
        if (!ev) break;
        ++drained;
        last_type = ev;
        last_info = cur;
        CHECK(ev == fs::HID_EVT_CONNECTED || ev == fs::HID_EVT_DISCONNECTED);
    }
    std::printf("  hotplug event ring: drained=%u last=%u product=%s\n",
                static_cast<unsigned>(drained), static_cast<unsigned>(last_type),
                last_info.product);
    CHECK(last_type == fs::HID_EVT_CONNECTED);
    CHECK(std::strcmp(last_info.product, "P5") == 0);
    CHECK(hp.connected());
    CHECK(b.live == 1);
}

// Деструктор закрывает открытое устройство ровно один раз; select того же
// index не переоткрывает, select другого — disconnect+connect.
static void test_hotplug_owner_lifecycle() {
    FakeBackend b;
    b.add("Alpha");
    b.add("Bravo");
    b.add("Charlie");
    fs::HidDeviceInfo info{};
    {
        fs::HidHotplug hp(&b);
        CHECK(hp.poll(0, &info) == fs::HID_EVT_CONNECTED);
        CHECK(b.live == 1 && b.opens == 1 && b.closes == 0);
        CHECK(hp.select(0));                          // тот же index
        CHECK(hp.poll(600000, &info) == 0);
        CHECK(b.opens == 1);
        CHECK(hp.select(2));
        CHECK(hp.poll(1200000, &info) == fs::HID_EVT_DISCONNECTED);
        CHECK(hp.poll(1200000, &info) == fs::HID_EVT_CONNECTED);
        CHECK(b.live == 1 && b.opens == 2 && b.closes == 1);
        CHECK(std::strcmp(info.product, "Charlie") == 0);
    }
    CHECK(b.live == 0 && b.closes == 2);   // деструктор закрыл последний
}

// nullptr-info и nullptr-backend не должны падать.
static void test_hotplug_null_inputs() {
    fs::HidHotplug null_hp(nullptr);
    CHECK(null_hp.poll(0, nullptr) == 0);
    CHECK(null_hp.enumerate(nullptr, 0) == 0);
    CHECK(!null_hp.select(0));
    CHECK(!null_hp.connected());
    CHECK(std::strcmp(null_hp.device_name(), "no radio") == 0);

    FakeBackend b;
    fs::HidHotplug hp(&b);
    CHECK(hp.poll(0, nullptr) == 0);
    CHECK(std::strcmp(hp.device_name(), "no radio") == 0);
    b.add("Pocket");
    CHECK(hp.poll(600000, nullptr) == fs::HID_EVT_CONNECTED);
    CHECK(std::strcmp(hp.device_name(), "Pocket") == 0);
    b.clear();
    CHECK(hp.poll(1200000, nullptr) == fs::HID_EVT_DISCONNECTED);
    CHECK(std::strcmp(hp.device_name(), "no radio") == 0);
}

// Глобальный API hid.h до hid_hotplug_init: безопасные значения по умолчанию.
static void test_hid_global_api_before_init() {
    fs::HidDeviceInfo info{};
    CHECK(fs::hid_enumerate(&info, 1) == 0);
    CHECK(!fs::hid_select_device(0));
    CHECK(fs::hid_poll_events(&info) == 0);
    CHECK(!fs::hid_connected());
    CHECK(std::strcmp(fs::hid_device_name(), "no radio") == 0);
    CHECK(fs::hid_hotplug_input() == nullptr);
    fs::hid_devices_sort(nullptr, 0);   // no-op без падения
}

// ── 3. Калибровка: краевые случаи чистых функций ──────────────────────

static void test_cal_nan_inf_all_axes() {
    const fs::StickCalibration c = fs::cal_default();
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    const f32 inf = std::numeric_limits<f32>::infinity();
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        CHECK(fs::cal_apply_axis(c, a, nan) == 0.0f);
        CHECK(finite_range(fs::cal_apply_axis(c, a, inf),
                           a == fs::CAL_THROTTLE ? 0.0f : -1.0f,
                           a == fs::CAL_THROTTLE ? 1.0f : 1.0f));
        CHECK(finite_range(fs::cal_apply_axis(c, a, -inf),
                           a == fs::CAL_THROTTLE ? 0.0f : -1.0f,
                           a == fs::CAL_THROTTLE ? 1.0f : 1.0f));
        CHECK(finite_range(fs::cal_apply_axis(c, a, 1e30f), -1.0f, 1.0f));
        CHECK(finite_range(fs::cal_apply_axis(c, a, -1e30f), -1.0f, 1.0f));
    }
    CHECK(fs::cal_apply_axis(c, fs::CAL_AXES, 1500.0f) == 0.0f);
    CHECK(fs::cal_apply_axis(c, 255, nan) == 0.0f);
}

static void test_cal_min_equals_max() {
    // min == max == center: структура невалидна, но apply обязан быть конечным.
    fs::StickCalibration c = fs::cal_default();
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        c.min[a] = c.max[a] = c.center[a] = 1500;
    }
    CHECK(!fs::cal_validate(c));
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        for (i32 raw = 1000; raw <= 2000; raw += 250) {
            const f32 v = fs::cal_apply_axis(c, a, static_cast<f32>(raw));
            CHECK(std::isfinite(v));
            CHECK(a == fs::CAL_THROTTLE ? (v >= 0.0f && v <= 1.0f) : (v >= -1.0f && v <= 1.0f));
        }
    }
    // Нормальные endpoints при min == max остаются рабочими.
    c.endpoint_lo[fs::CAL_ROLL] = 1000;
    c.endpoint_hi[fs::CAL_ROLL] = 2000;
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 2000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 1000.0f), -1.0f, 1e-6f);
    // Битые endpoints: перевёрнутые и слишком узкие → нейтраль.
    fs::StickCalibration bad = fs::cal_default();
    bad.endpoint_hi[fs::CAL_ROLL] = bad.endpoint_lo[fs::CAL_ROLL] - 1;
    CHECK(fs::cal_apply_axis(bad, fs::CAL_ROLL, 1500.0f) == 0.0f);
    bad.endpoint_hi[fs::CAL_PITCH] = static_cast<i16>(bad.endpoint_lo[fs::CAL_PITCH] + 99);
    CHECK(fs::cal_apply_axis(bad, fs::CAL_PITCH, 1500.0f) == 0.0f);
}

static void test_cal_invert_each_axis() {
    fs::StickCalibration plain = fs::cal_default();
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        fs::StickCalibration inv = plain;
        inv.reverse_mask = static_cast<u8>(1u << a);
        CHECK(fs::cal_validate(inv));
        for (i32 raw = 1000; raw <= 2000; raw += 100) {
            const f32 p = fs::cal_apply_axis(plain, a, static_cast<f32>(raw));
            const f32 v = fs::cal_apply_axis(inv, a, static_cast<f32>(raw));
            if (a == fs::CAL_THROTTLE) CHECK_NEAR(v, 1.0f - p, 1e-6f);
            else CHECK_NEAR(v, -p, 1e-6f);
            // Соседние оси не затронуты инверсией.
            for (u32 o = 0; o < fs::CAL_AXES; ++o) {
                if (o == a) continue;
                CHECK(fs::cal_apply_axis(inv, o, static_cast<f32>(raw)) ==
                      fs::cal_apply_axis(plain, o, static_cast<f32>(raw)));
            }
        }
    }
    // Комбинация инверсий: двойная инверсия = без инверсии.
    fs::StickCalibration twice = plain;
    twice.reverse_mask = 0x03;   // roll + pitch
    CHECK_NEAR(fs::cal_apply_axis(twice, fs::CAL_ROLL, 1800.0f),
               -fs::cal_apply_axis(plain, fs::CAL_ROLL, 1800.0f), 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(twice, fs::CAL_THROTTLE, 1800.0f),
               fs::cal_apply_axis(plain, fs::CAL_THROTTLE, 1800.0f), 1e-6f);
}

static void test_cal_deadband_boundary() {
    fs::StickCalibration c = fs::cal_default();
    c.deadband[fs::CAL_ROLL] = 20;
    // Ровно граница: |d| == db → 0; чуть больше → маленькое ненулевое.
    CHECK(fs::cal_apply_axis(c, fs::CAL_ROLL, 1520.0f) == 0.0f);
    CHECK(fs::cal_apply_axis(c, fs::CAL_ROLL, 1480.0f) == 0.0f);
    CHECK(fs::cal_apply_axis(c, fs::CAL_ROLL, 1520.5f) > 0.0f);
    CHECK(fs::cal_apply_axis(c, fs::CAL_ROLL, 1479.5f) < 0.0f);
    // За краем полный ход по-прежнему ±1.
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 2000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 1000.0f), -1.0f, 1e-6f);

    // Асимметричный центр: мёртвая зона зажимается по меньшей стороне.
    fs::StickCalibration asym = fs::cal_default();
    asym.center[fs::CAL_PITCH] = 1950;
    asym.deadband[fs::CAL_PITCH] = 500;   // room = 50 → db = 49
    CHECK_NEAR(fs::cal_apply_axis(asym, fs::CAL_PITCH, 2000.0f), 1.0f, 1e-6f);
    CHECK(fs::cal_apply_axis(asym, fs::CAL_PITCH, 1901.0f) == 0.0f);
    CHECK(std::isfinite(fs::cal_apply_axis(asym, fs::CAL_PITCH, 1000.0f)));
}

static void test_cal_throttle_separate() {
    fs::StickCalibration c = fs::cal_default();
    const f32 base = fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1250.0f);
    c.center[fs::CAL_THROTTLE] = 1800;   // центр газа не влияет
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1250.0f), base, 1e-6f);

    // Reverse применяется до deadband: полный газ при инверсии гасится в 0.
    c = fs::cal_default();
    c.reverse_mask = static_cast<u8>(1u << fs::CAL_THROTTLE);
    c.deadband[fs::CAL_THROTTLE] = 30;
    CHECK(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 2000.0f) == 0.0f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1000.0f), 1.0f, 1e-6f);

    // Trim сдвигает idle газа: 1400 → 0, 1700 → 0.5, 2000 → 1.
    c = fs::cal_default();
    c.trim[fs::CAL_THROTTLE] = 400;
    CHECK(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1400.0f) == 0.0f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1700.0f), 0.5f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 2000.0f), 1.0f, 1e-6f);

    // Idle зажимается: не выше hi-100 даже при большом trim.
    c = fs::cal_default();
    c.endpoint_lo[fs::CAL_THROTTLE] = 1900;
    c.trim[fs::CAL_THROTTLE] = 400;   // 1900+400 → tlo = 1900
    CHECK(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 1900.0f) == 0.0f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_THROTTLE, 2000.0f), 1.0f, 1e-6f);

    // Огромная мёртвая зона не даёт деления на 0 и не выходит из [0,1].
    c = fs::cal_default();
    c.deadband[fs::CAL_THROTTLE] = 500;
    for (i32 raw = 900; raw <= 2100; raw += 100) {
        CHECK(finite_range(fs::cal_apply_axis(c, fs::CAL_THROTTLE, static_cast<f32>(raw)),
                           0.0f, 1.0f));
    }
}

static void test_cal_asymmetric_endpoints() {
    fs::StickCalibration c = fs::cal_default();
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        c.endpoint_lo[a] = 950;
        c.endpoint_hi[a] = 2050;
    }
    CHECK(fs::cal_validate(c));
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 950.0f), -1.0f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 2050.0f), 1.0f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(c, fs::CAL_ROLL, 1500.0f), 0.0f, 1e-6f);

    // Монотонность по всему ходу для каждой оси.
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        f32 prev = -2.0f;
        for (i32 raw = 950; raw <= 2050; raw += 25) {
            const f32 v = fs::cal_apply_axis(c, a, static_cast<f32>(raw));
            CHECK(std::isfinite(v));
            CHECK(v >= prev - 1e-6f);
            prev = v;
        }
    }

    // Слишком узкий рабочий диапазон (< 100 us) защищён: нейтраль.
    fs::StickCalibration narrow = fs::cal_default();
    narrow.min[fs::CAL_YAW] = 800;
    narrow.max[fs::CAL_YAW] = 820;
    narrow.center[fs::CAL_YAW] = 810;
    narrow.endpoint_lo[fs::CAL_YAW] = 805;
    narrow.endpoint_hi[fs::CAL_YAW] = 815;
    CHECK(fs::cal_validate(narrow));
    CHECK(fs::cal_apply_axis(narrow, fs::CAL_YAW, 815.0f) == 0.0f);   // hi-lo = 10

    // Тот же центр с рабочим диапазоном 120 us даёт полный ход.
    narrow.max[fs::CAL_YAW] = 920;
    narrow.endpoint_hi[fs::CAL_YAW] = 920;
    CHECK(fs::cal_validate(narrow));
    CHECK_NEAR(fs::cal_apply_axis(narrow, fs::CAL_YAW, 920.0f), 1.0f, 1e-6f);
    CHECK_NEAR(fs::cal_apply_axis(narrow, fs::CAL_YAW, 800.0f), -1.0f, 1e-6f);
}

// Инварианты выхода: нет NaN/Inf, throttle в [0,1], оси в [-1,1].
static void check_invariants(const fs::StickCalibration& c, const char* what) {
    static const f32 raws[] = {-32768.0f, -5000.0f, 0.0f, 799.0f, 800.0f, 999.0f,
                               1000.0f, 1249.0f, 1499.0f, 1500.0f, 1501.0f,
                               1750.0f, 1999.0f, 2000.0f, 2001.0f, 2200.0f,
                               5000.0f, 32767.0f};
    for (u32 i = 0; i < sizeof(raws) / sizeof(raws[0]); ++i) {
        for (u32 a = 0; a < fs::CAL_AXES; ++a) {
            const f32 v = fs::cal_apply_axis(c, a, raws[i]);
            const bool ok = a == fs::CAL_THROTTLE ? finite_range(v, 0.0f, 1.0f)
                                                 : finite_range(v, -1.0f, 1.0f);
            if (!ok) {
                std::printf("FAIL invariants(%s): a=%u raw=%.1f v=%.6f\n", what,
                            static_cast<unsigned>(a), static_cast<double>(raws[i]),
                            static_cast<double>(v));
                ++failures;
            }
        }
    }
    // Массивный и семпловый пути дают те же значения.
    i16 raw4[fs::CAL_AXES] = {32767, -32768, 0, 1500};
    f32 out[fs::CAL_AXES];
    fs::cal_apply_raw(c, raw4, out);
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        CHECK(out[a] == fs::cal_apply_axis(c, a, static_cast<f32>(raw4[a])));
    }
    fs::StickSample s = sample4(2000, 1000, 1500, 1550);
    fs::cal_apply(c, s, out);
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        CHECK(out[a] == fs::cal_apply_axis(c, a, static_cast<f32>(s.ch[a])));
    }
}

static void test_cal_invariants_grid() {
    fs::StickCalibration base = fs::cal_default();
    check_invariants(base, "default");

    fs::StickCalibration rev = base;
    rev.reverse_mask = 0x0F;
    check_invariants(rev, "all-reversed");

    fs::StickCalibration db = base;
    for (u32 a = 0; a < fs::CAL_AXES; ++a) db.deadband[a] = 100;
    check_invariants(db, "deadband");

    fs::StickCalibration trim = base;
    trim.trim[fs::CAL_ROLL] = 200;
    trim.trim[fs::CAL_THROTTLE] = -150;
    check_invariants(trim, "trim");

    fs::StickCalibration asym = base;
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        asym.center[a] = 1400;
        asym.endpoint_lo[a] = 900;
        asym.endpoint_hi[a] = 2100;
    }
    check_invariants(asym, "asymmetric");

    fs::StickCalibration all = base;
    all.reverse_mask = 0x05;
    all.deadband[fs::CAL_ROLL] = 50;
    all.trim[fs::CAL_YAW] = -100;
    all.endpoint_lo[fs::CAL_THROTTLE] = 980;
    all.endpoint_hi[fs::CAL_THROTTLE] = 2012;
    check_invariants(all, "combined");
}

// ── 4. Захват окна калибровки ─────────────────────────────────────────

static void test_capture_window_limits() {
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 0);
    CHECK(cap.target == 16);                    // минимум окна
    CHECK(!fs::cal_capture_full(cap));
    fs::cal_capture_begin(cap, 15);
    CHECK(cap.target == 16);
    fs::cal_capture_begin(cap, 16);
    CHECK(cap.target == 16);
    fs::cal_capture_begin(cap, fs::CAL_CAPTURE_MAX + 1);
    CHECK(cap.target == fs::CAL_CAPTURE_MAX);   // максимум окна
}

static void test_capture_clamp_and_full() {
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 16);
    CHECK(fs::cal_capture_push(cap, sample4(-30000, 30000, 799, 2201)));
    // Семплы зажимаются в допустимый raw-диапазон.
    CHECK(cap.v[fs::CAL_ROLL][0] == fs::CAL_RAW_LIMIT_LO);
    CHECK(cap.v[fs::CAL_PITCH][0] == fs::CAL_RAW_LIMIT_HI);
    CHECK(cap.v[fs::CAL_THROTTLE][0] == fs::CAL_RAW_LIMIT_LO);
    CHECK(cap.v[fs::CAL_YAW][0] == fs::CAL_RAW_LIMIT_HI);
    for (u32 i = 1; i < 16; ++i) CHECK(fs::cal_capture_push(cap, neutral_sample()));
    CHECK(fs::cal_capture_full(cap));
    CHECK(!fs::cal_capture_push(cap, neutral_sample()));   // окно уже полно
    CHECK(cap.count == 16);
}

static void test_capture_empty_and_incomplete() {
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 32);
    fs::CalCaptureResult r;
    r.min[0] = 123;   // finish очищает out даже при отказе
    CHECK(!fs::cal_capture_finish(cap, r));
    CHECK(r.min[0] == 0);
    CHECK(!r.complete);
    CHECK(r.moved_mask == 0);
    fs::StickCalibration c = fs::cal_default();
    CHECK(!fs::cal_capture_apply(cap, c));

    for (u32 i = 0; i < 10; ++i) CHECK(fs::cal_capture_push(cap, neutral_sample()));
    CHECK(!fs::cal_capture_finish(cap, r));     // неполное окно
    CHECK(!r.complete);
    CHECK(r.moved_mask == 0);
    CHECK(!fs::cal_capture_apply(cap, c));
}

static void test_capture_partial_axes() {
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 64);
    for (u32 i = 0; i < 64; ++i) {
        const i16 r = (i % 2 == 0) ? 1100 : 1900;
        CHECK(fs::cal_capture_push(cap, sample4(r, 1500, 1200, 1500)));
    }
    fs::CalCaptureResult r;
    CHECK(fs::cal_capture_finish(cap, r));
    CHECK(r.complete);
    CHECK(r.moved_mask == (1u << fs::CAL_ROLL));   // двигался только roll

    fs::StickCalibration c = fs::cal_default();
    c.trim[fs::CAL_PITCH] = 33;
    c.deadband[fs::CAL_YAW] = 11;
    c.reverse_mask = 0x08;                          // yaw reverse сохраняется
    CHECK(fs::cal_capture_apply(cap, c));
    CHECK(c.endpoint_lo[fs::CAL_ROLL] == r.min[fs::CAL_ROLL]);
    CHECK(c.endpoint_hi[fs::CAL_ROLL] == r.max[fs::CAL_ROLL]);
    // Остальные оси не тронуты.
    CHECK(c.min[fs::CAL_PITCH] == 1000);
    CHECK(c.center[fs::CAL_PITCH] == 1500);
    CHECK(c.trim[fs::CAL_PITCH] == 33);
    CHECK(c.deadband[fs::CAL_YAW] == 11);
    CHECK(c.reverse_mask == 0x08);
    CHECK(fs::cal_validate(c));
}

static void test_capture_min_equals_max() {
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 32);
    for (u32 i = 0; i < 32; ++i) {
        CHECK(fs::cal_capture_push(cap, sample4(1500, 1500, 1000, 1500)));
    }
    fs::CalCaptureResult r;
    CHECK(fs::cal_capture_finish(cap, r));
    CHECK(r.complete);
    CHECK(r.moved_mask == 0);   // стик не двигался
    fs::StickCalibration c = fs::cal_default();
    CHECK(!fs::cal_capture_apply(cap, c));
    CHECK(c.endpoint_hi[fs::CAL_ROLL] == 2000);
}

// ── 5. Персистентность калибровки (файл ace_radio.cal) ────────────────

static const char* QA_CAL_PATH = "ace_radio_qa.cal";
static const char* QA_CAL_TMP = "ace_radio_qa.cal.tmp";

static void qa_cal_cleanup() {
    std::remove(QA_CAL_PATH);
    std::remove(QA_CAL_TMP);
}

static u32 qa_file_size(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return 0xFFFFFFFFu;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fclose(f);
    return n < 0 ? 0xFFFFFFFFu : static_cast<u32>(n);
}

static bool qa_write_bytes(const char* path, const u8* data, u32 n) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data, 1, n, f) == static_cast<size_t>(n);
    std::fclose(f);
    return ok;
}

static u32 qa_fnv1a32(const u8* data, u32 len) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

static void qa_put_u32(u8* p, u32 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>((v >> 8) & 0xFFu);
    p[2] = static_cast<u8>((v >> 16) & 0xFFu);
    p[3] = static_cast<u8>(v >> 24);
}

// Полный валидный по заголовку/CRC файл с произвольным payload.
static void qa_make_file(u8* buf, const u8* payload) {
    buf[0] = 'F'; buf[1] = 'S'; buf[2] = 'R'; buf[3] = 'C';
    put_u16le(buf + 4, fs::RADIO_CAL_FILE_VERSION);
    put_u16le(buf + 6, static_cast<u16>(fs::CAL_BLOB_SIZE));
    std::memcpy(buf + 8, payload, fs::CAL_BLOB_SIZE);
    qa_put_u32(buf + 8 + fs::CAL_BLOB_SIZE, qa_fnv1a32(buf, 8 + fs::CAL_BLOB_SIZE));
}

static bool same_cal(const fs::StickCalibration& a, const fs::StickCalibration& b) {
    if (a.version != b.version || a.reverse_mask != b.reverse_mask) return false;
    for (u32 i = 0; i < fs::CAL_AXES; ++i) {
        if (a.min[i] != b.min[i] || a.max[i] != b.max[i] || a.center[i] != b.center[i]) return false;
        if (a.trim[i] != b.trim[i] || a.deadband[i] != b.deadband[i]) return false;
        if (a.endpoint_lo[i] != b.endpoint_lo[i] || a.endpoint_hi[i] != b.endpoint_hi[i]) return false;
    }
    return true;
}

static void test_radio_cal_file_roundtrip_and_reset() {
    qa_cal_cleanup();
    CHECK(fs::radio_cal_set_path(QA_CAL_PATH));

    // Нет файла: отказ, cal не меняется, reset идемпотентен.
    fs::StickCalibration cal = fs::cal_default();
    cal.center[fs::CAL_PITCH] = 1493;   // маркер
    CHECK(!fs::radio_cal_load(cal));
    CHECK(cal.center[fs::CAL_PITCH] == 1493);
    CHECK(fs::radio_cal_reset());
    CHECK(fs::radio_cal_reset());

    // Round-trip калибровки, снятой захватом окна (а не руками).
    fs::CalCapture cap;
    fs::cal_capture_begin(cap, 256);
    for (u32 i = 0; i < 256; ++i) {
        const i16 v = static_cast<i16>(1000 + static_cast<i16>(i % 128) * 8);
        fs::cal_capture_push(cap, sample4(v, static_cast<i16>(2000 - (v - 1000)),
                                        static_cast<i16>(1000 + (i % 100) * 10), v));
    }
    fs::StickCalibration captured = fs::cal_default();
    CHECK(fs::cal_capture_apply(cap, captured));
    CHECK(fs::cal_validate(captured));
    captured.reverse_mask = 0x06;
    captured.deadband[fs::CAL_ROLL] = 17;

    CHECK(fs::radio_cal_save(captured));
    CHECK(qa_file_size(QA_CAL_PATH) == fs::RADIO_CAL_FILE_SIZE);
    CHECK(qa_file_size(QA_CAL_TMP) == 0xFFFFFFFFu);   // .tmp убран
    fs::StickCalibration loaded = fs::cal_default();
    CHECK(fs::radio_cal_load(loaded));
    CHECK(same_cal(captured, loaded));

    // Перезапись поверх существующего файла.
    loaded.center[fs::CAL_YAW] = 1511;
    loaded.deadband[fs::CAL_YAW] = 9;
    CHECK(fs::cal_validate(loaded));
    CHECK(fs::radio_cal_save(loaded));
    fs::StickCalibration again = fs::cal_default();
    CHECK(fs::radio_cal_load(again));
    CHECK(same_cal(loaded, again));

    // reset удаляет файл, load после этого отказывает.
    CHECK(fs::radio_cal_reset());
    CHECK(qa_file_size(QA_CAL_PATH) == 0xFFFFFFFFu);
    CHECK(!fs::radio_cal_load(again));

    qa_cal_cleanup();
}

static void test_radio_cal_file_corruption() {
    qa_cal_cleanup();
    CHECK(fs::radio_cal_set_path(QA_CAL_PATH));

    u8 buf[fs::RADIO_CAL_FILE_SIZE + 8];
    u8 payload[fs::CAL_BLOB_SIZE];
    CHECK(fs::cal_save(fs::cal_default(), payload, fs::CAL_BLOB_SIZE));

    fs::StickCalibration cal = fs::cal_default();
    cal.center[fs::CAL_ROLL] = 1489;   // маркер: ошибки не должны его менять

    // Чужая версия файла.
    qa_make_file(buf, payload);
    put_u16le(buf + 4, static_cast<u16>(fs::RADIO_CAL_FILE_VERSION + 1));
    qa_put_u32(buf + 8 + fs::CAL_BLOB_SIZE, qa_fnv1a32(buf, 8 + fs::CAL_BLOB_SIZE));
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE));
    CHECK(!fs::radio_cal_load(cal));

    // Обрезанный blob ровно на один байт.
    qa_make_file(buf, payload);
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE - 1));
    CHECK(!fs::radio_cal_load(cal));

    // Верная CRC, но payload объявляет версию раскладки 2.
    put_u16le(payload, static_cast<u16>(fs::CAL_VERSION + 1));
    qa_make_file(buf, payload);
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE));
    CHECK(!fs::radio_cal_load(cal));
    CHECK(fs::cal_save(fs::cal_default(), payload, fs::CAL_BLOB_SIZE));

    // NaN-подобный payload: center[0] = 0x7FFF (32767) при верной CRC.
    // i16 не бывает NaN, но 0x7FFF/0x7E00 — худшие бит-паттерны f16 NaN.
    payload[2 + 2 * fs::CAL_AXES * 2] = 0xFF;      // center[0] low
    payload[2 + 2 * fs::CAL_AXES * 2 + 1] = 0x7F;  // center[0] high
    qa_make_file(buf, payload);
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE));
    CHECK(!fs::radio_cal_load(cal));
    CHECK(fs::cal_save(fs::cal_default(), payload, fs::CAL_BLOB_SIZE));

    // Верная CRC, валидные числа, но reverse_mask с битом несуществующей оси.
    payload[fs::CAL_BLOB_SIZE - 1] = 0x10;
    qa_make_file(buf, payload);
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE));
    CHECK(!fs::radio_cal_load(cal));

    // Маркер не изменился ни после одной ошибки.
    CHECK(cal.center[fs::CAL_ROLL] == 1489);

    qa_cal_cleanup();
}

static void test_radio_cal_path_and_save_edges() {
    qa_cal_cleanup();
    CHECK(fs::radio_cal_set_path(QA_CAL_PATH));

    // Невалидную калибровку не сохраняем и не портим существующий файл.
    CHECK(fs::radio_cal_save(fs::cal_default()));
    fs::StickCalibration bad = fs::cal_default();
    bad.version = 99;
    CHECK(!fs::radio_cal_save(bad));
    fs::StickCalibration loaded = fs::cal_default();
    CHECK(fs::radio_cal_load(loaded));
    CHECK(same_cal(loaded, fs::cal_default()));

    // Каталога нет: сохранение отказывает без падения.
    CHECK(fs::radio_cal_set_path("qa_no_such_dir/ace.cal"));
    CHECK(!fs::radio_cal_save(fs::cal_default()));
    CHECK(fs::radio_cal_set_path(QA_CAL_PATH));

    // Граница длины пути: RADIO_CAL_PATH_MAX-1 можно, RADIO_CAL_PATH_MAX нельзя.
    char long_ok[fs::RADIO_CAL_PATH_MAX];
    std::memset(long_ok, 'a', sizeof(long_ok) - 1);
    long_ok[sizeof(long_ok) - 1] = '\0';
    CHECK(fs::radio_cal_set_path(long_ok));
    char too_long[fs::RADIO_CAL_PATH_MAX + 1];
    std::memset(too_long, 'a', sizeof(too_long) - 1);
    too_long[sizeof(too_long) - 1] = '\0';
    CHECK(!fs::radio_cal_set_path(too_long));
    CHECK(std::strcmp(fs::radio_cal_path(), long_ok) == 0);   // путь не изменился

#ifdef _WIN32
    // Read-only файл: remove не работает → reset честно возвращает false,
    // после снятия атрибута файл удаляется.
    CHECK(fs::radio_cal_set_path(QA_CAL_PATH));
    u8 buf[fs::RADIO_CAL_FILE_SIZE];
    u8 payload[fs::CAL_BLOB_SIZE];
    CHECK(fs::cal_save(fs::cal_default(), payload, fs::CAL_BLOB_SIZE));
    qa_make_file(buf, payload);
    CHECK(qa_write_bytes(QA_CAL_PATH, buf, fs::RADIO_CAL_FILE_SIZE));
    CHECK(_chmod(QA_CAL_PATH, _S_IREAD) == 0);
    CHECK(!fs::radio_cal_reset());
    CHECK(qa_file_size(QA_CAL_PATH) == fs::RADIO_CAL_FILE_SIZE);
    CHECK(_chmod(QA_CAL_PATH, _S_IWRITE) == 0);
    CHECK(fs::radio_cal_reset());
#endif

    CHECK(fs::radio_cal_set_path(fs::RADIO_CAL_DEFAULT_PATH));
    qa_cal_cleanup();
}

// ── 6. Мастер калибровки + hot plug: отключение во время захвата ───────

static void test_wizard_disconnect_during_calibration() {
    const char* path = "ace_radio_qa_wizard.cal";
    std::remove(path);
    CHECK(fs::radio_cal_set_path(path));
    fs::radio_cal_clear();
    CHECK(!fs::radio_cal_is_calibrated());

    FakeBackend b;
    fs::HidHotplug hp(&b);
    fs::HidDeviceInfo info{};
    b.add("Pocket", "S1");
    CHECK(hp.poll(0, &info) == fs::HID_EVT_CONNECTED);

    fs::radio_cal_start();
    CHECK(fs::radio_cal_step() == fs::RADIO_CAL_RANGE);
    // Шаг RANGE без таймаута: полный ход по всем осям, затем Enter.
    for (u32 i = 0; i < 64; ++i) {
        const i16 lo = static_cast<i16>(1000 + static_cast<i16>(i) * 16);
        const i16 hi = static_cast<i16>(2000 - static_cast<i16>(i) * 16);
        fs::radio_cal_feed(sample4(hi, lo, lo, hi));
    }
    fs::radio_cal_feed(neutral_sample());
    fs::radio_cal_range_finish();
    CHECK(fs::radio_cal_step() == fs::RADIO_CAL_DETECT);

    // Пульт выключили в середине автодетекта.
    b.clear();
    CHECK(hp.poll(600000, &info) == fs::HID_EVT_DISCONNECTED);
    CHECK(!hp.connected());
    CHECK(b.live == 0);
    CHECK(b.closes == 1);

    // В цикле ввод переключился на fallback; мастер обязан выдержать
    // дальнейшие семплы, не потерять прогресс и не сохранить мусор.
    for (u32 a = 0; a < fs::CAL_AXES; ++a) {
        for (u32 i = 0; i < 32; ++i) {
            fs::StickSample s = neutral_sample();
            s.ch[a] = static_cast<i16>(1000 + static_cast<i32>(i) * 1000 / 31);
            fs::radio_cal_feed(s);
        }
        fs::radio_cal_detect_next();
    }
    CHECK(fs::radio_cal_step() == fs::RADIO_CAL_REVIEW);
    CHECK(fs::radio_cal_can_save());   // все оси найдены, диапазон полный
    fs::radio_cal_cancel();
    CHECK(fs::radio_cal_step() == fs::RADIO_CAL_IDLE);
    CHECK(!fs::radio_cal_is_calibrated());   // ничего не сохранено
    fs::StickCalibration none = fs::cal_default();
    CHECK(!fs::radio_cal_load(none));        // файла нет

    // Повторное подключение: мастер стартует заново.
    b.add("Pocket", "S1");
    CHECK(hp.poll(1200000, &info) == fs::HID_EVT_CONNECTED);
    fs::radio_cal_start();
    CHECK(fs::radio_cal_step() == fs::RADIO_CAL_RANGE);
    fs::radio_cal_cancel();

    std::remove(path);
    CHECK(fs::radio_cal_set_path(fs::RADIO_CAL_DEFAULT_PATH));
}

// ── 7. Гейт реального пульта в loop.cpp ───────────────────────────────
//
// rc[0] = throttle 0..1 (raw 1000..2000), rc[1..3] = R/P/Y −1..1.
// Нейтраль Mode 2 = {0,0,0,0} = газ 1000, остальные 1500.

namespace gate_test {

using namespace ::fs;
using namespace ::fs::fs;

static void reset_state() {
    drone_profile_apply(drone_profile_default());
    g_radio_connected = false;
    g_replay_playing = false;
    g_sample = neutral_sample();
}

static void apply_cal(const StickCalibration& cal) {
    DroneProfile p = drone_profile_default();
    p.radio_cal = cal;
    p.radio_cal_valid = true;
    drone_profile_apply(p);
}

static void check_rc_invariants(const f32 rc[4]) {
    bool ok = true;
    for (u32 i = 0; i < 4; ++i) ok = ok && std::isfinite(rc[i]);
    ok = ok && finite_range(rc[0], 0.0f, 1.0f);
    for (u32 i = 1; i < 4; ++i) ok = ok && finite_range(rc[i], -1.0f, 1.0f);
    if (!ok) {
        std::printf("FAIL gate rc invariants: %.4f %.4f %.4f %.4f\n",
                    static_cast<double>(rc[0]), static_cast<double>(rc[1]),
                    static_cast<double>(rc[2]), static_cast<double>(rc[3]));
        ++failures;
    }
}

// Без калибровки реальный пульт игнорируется: любой стик → нейтраль.
static void test_gate_closed_uncalibrated() {
    reset_state();
    g_radio_connected = true;
    g_replay_playing = false;
    const StickSample deflected = sample4(2000, 1000, 2000, 1000);
    g_sample = deflected;
    FCInput in = make_fc_input(BodyState{}, 1);
    for (u32 i = 0; i < 4; ++i) CHECK(in.rc[i] == 0.0f);
    // Тот же результат при любом положении стиков: гейт не пропускает ввод.
    g_sample = sample4(1234, 1567, 1890, 1010);
    in = make_fc_input(BodyState{}, 2);
    for (u32 i = 0; i < 4; ++i) CHECK(in.rc[i] == 0.0f);
    check_rc_invariants(in.rc);

    // rc = 0 эквивалентно нейтрали Mode 2 через калибровку по умолчанию:
    // газ 1000 → 0, остальные 1500 → 0.
    f32 neutral[CAL_AXES];
    cal_apply(cal_default(), neutral_sample(), neutral);
    for (u32 i = 0; i < 4; ++i) CHECK(neutral[i] == 0.0f);
}

// После калибровки реальный пульт идёт через cal_apply; порядок осей Mode 2.
static void test_gate_open_calibrated() {
    reset_state();
    apply_cal(cal_default());
    CHECK(drone_profile_current().radio_cal_valid);
    g_radio_connected = true;
    g_replay_playing = false;
    g_sample = sample4(2000, 1750, 1250, 1500);

    const FCInput in = make_fc_input(BodyState{}, 1);
    CHECK_NEAR(in.rc[0], 0.25f, 1e-6f);   // throttle ← CAL_THROTTLE
    CHECK_NEAR(in.rc[1], 1.0f, 1e-6f);    // roll     ← CAL_ROLL
    CHECK_NEAR(in.rc[2], 0.5f, 1e-6f);    // pitch    ← CAL_PITCH
    CHECK_NEAR(in.rc[3], 0.0f, 1e-6f);    // yaw      ← CAL_YAW
    check_rc_invariants(in.rc);

    // Совпадает с прямой cal_apply.
    f32 ref[CAL_AXES];
    cal_apply(drone_profile_current().radio_cal, g_sample, ref);
    CHECK(in.rc[0] == ref[CAL_THROTTLE]);
    CHECK(in.rc[1] == ref[CAL_ROLL]);
    CHECK(in.rc[2] == ref[CAL_PITCH]);
    CHECK(in.rc[3] == ref[CAL_YAW]);
}

// Клавиатурный эмулятор не гейтится и не калибруется: сырые 1000..2000 → rc.
static void test_gate_emulator_passthrough() {
    // Без калибровки.
    reset_state();
    g_radio_connected = false;
    g_replay_playing = false;
    g_sample = sample4(2000, 1000, 1500, 1000);
    FCInput in = make_fc_input(BodyState{}, 1);
    CHECK_NEAR(in.rc[0], 0.5f, 1e-6f);
    CHECK_NEAR(in.rc[1], 1.0f, 1e-6f);
    CHECK_NEAR(in.rc[2], -1.0f, 1e-6f);
    CHECK_NEAR(in.rc[3], -1.0f, 1e-6f);

    // С валидной калибровкой эмулятор по-прежнему не калибруется.
    StickCalibration rev = cal_default();
    rev.reverse_mask = 0x0F;
    apply_cal(rev);
    g_sample = sample4(2000, 1000, 1500, 1000);
    in = make_fc_input(BodyState{}, 2);
    CHECK_NEAR(in.rc[0], 0.5f, 1e-6f);
    CHECK_NEAR(in.rc[1], 1.0f, 1e-6f);
    CHECK_NEAR(in.rc[2], -1.0f, 1e-6f);
    CHECK_NEAR(in.rc[3], -1.0f, 1e-6f);
    check_rc_invariants(in.rc);
}

// Replay не гейтится: без калибровки работает, с калибровкой применяет cal.
static void test_gate_replay() {
    reset_state();
    g_radio_connected = false;
    g_replay_playing = true;
    g_sample = sample4(1750, 1250, 2000, 1500);

    FCInput in = make_fc_input(BodyState{}, 1);   // нет калибровки → passthrough
    CHECK_NEAR(in.rc[0], 1.0f, 1e-6f);
    CHECK_NEAR(in.rc[1], 0.5f, 1e-6f);
    CHECK_NEAR(in.rc[2], -0.5f, 1e-6f);

    // Пульт подключён, но replay активен: без калибровки replay не блокируется.
    g_radio_connected = true;
    in = make_fc_input(BodyState{}, 2);
    CHECK_NEAR(in.rc[0], 1.0f, 1e-6f);
    CHECK_NEAR(in.rc[1], 0.5f, 1e-6f);

    // С калибровкой replay идёт через cal_apply (сырые семплы таймлайна).
    apply_cal(cal_default());
    in = make_fc_input(BodyState{}, 3);
    f32 ref[CAL_AXES];
    cal_apply(drone_profile_current().radio_cal, g_sample, ref);
    CHECK(in.rc[0] == ref[CAL_THROTTLE]);
    CHECK(in.rc[1] == ref[CAL_ROLL]);
    check_rc_invariants(in.rc);
}

// Инварианты гейта на сетке калибровок и положений стиков.
static void test_gate_invariants() {
    StickCalibration variants[4];
    variants[0] = cal_default();
    variants[1] = cal_default();
    variants[1].reverse_mask = 0x0F;
    variants[2] = cal_default();
    for (u32 a = 0; a < CAL_AXES; ++a) variants[2].deadband[a] = 80;
    variants[3] = cal_default();
    for (u32 a = 0; a < CAL_AXES; ++a) {
        variants[3].center[a] = 1400;
        variants[3].endpoint_lo[a] = 900;
        variants[3].endpoint_hi[a] = 2100;
    }
    // Договор StickSample: сырые каналы 1000..2000. Вне этого диапазона
    // passthrough-ветка не клампит (её источником может быть только
    // эмулятор/геймпад, которые сами держат 1000..2000), а cal_apply клампит.
    const i16 raws[] = {1000, 1250, 1500, 1750, 2000};

    for (u32 v = 0; v < 4; ++v) {
        for (u32 radio = 0; radio < 2; ++radio) {
            for (u32 replay = 0; replay < 2; ++replay) {
                for (u32 calibrated = 0; calibrated < 2; ++calibrated) {
                    reset_state();
                    if (calibrated) apply_cal(variants[v]);
                    g_radio_connected = radio != 0;
                    g_replay_playing = replay != 0;
                    for (u32 i = 0; i < 5; ++i) {
                        g_sample = sample4(raws[i], raws[4 - i], raws[i], raws[(i + 2) % 5]);
                        const FCInput in = make_fc_input(BodyState{}, i);
                        check_rc_invariants(in.rc);
                        if (radio && !calibrated && !replay) {
                            for (u32 k = 0; k < 4; ++k) CHECK(in.rc[k] == 0.0f);
                        }
                    }
                }
            }
        }
    }
}

// Гейт следует за сохранённой калибровкой: commit открывает, clear закрывает.
static void test_gate_follows_persisted_calibration() {
    const char* path = "ace_radio_qa_gate.cal";
    std::remove(path);
    CHECK(radio_cal_set_path(path));
    radio_cal_clear();          // гейт закрыт
    reset_state();
    CHECK(!radio_cal_is_calibrated());
    g_radio_connected = true;
    g_replay_playing = false;
    g_sample = sample4(2000, 1000, 2000, 1000);
    FCInput in = make_fc_input(BodyState{}, 1);
    for (u32 i = 0; i < 4; ++i) CHECK(in.rc[i] == 0.0f);

    StickCalibration cal = cal_default();
    cal.deadband[0] = 10;
    CHECK(radio_cal_commit(cal));   // файл + профиль
    CHECK(radio_cal_is_calibrated());
    in = make_fc_input(BodyState{}, 2);
    CHECK_NEAR(in.rc[1], 1.0f, 1e-6f);
    CHECK_NEAR(in.rc[0], 1.0f, 1e-6f);

    radio_cal_clear();             // файл удалён, гейт закрыт
    CHECK(!radio_cal_is_calibrated());
    in = make_fc_input(BodyState{}, 3);
    for (u32 i = 0; i < 4; ++i) CHECK(in.rc[i] == 0.0f);

    std::remove(path);
    CHECK(radio_cal_set_path(RADIO_CAL_DEFAULT_PATH));
    reset_state();
}

// A4-21: axis mapping применяется к отчётам пульта до калибровки.
// Layout UNKNOWN (эмулятор/геймпад) не переставляется.
static void test_gate_axis_mapping() {
    reset_state();
    apply_cal(cal_default());
    g_radio_connected = true;
    g_replay_playing = false;
    g_sample = sample4(2000, 1000, 1500, 1500);   // ch0=2000 ch1=1000 ch2=ch3=1500
    g_sample.layout = HID_LAYOUT_UNKNOWN;
    g_sample.axis_count = 8;

    const HidAxisMap taer = {{1, 2, 0, 3}};
    hid_set_axis_map(taer);
    // Эмулятор уже в логическом порядке: mapping не применяется.
    FCInput in = make_fc_input(BodyState{}, 1);
    CHECK_NEAR(in.rc[1], 1.0f, 1e-6f);    // roll = ch0
    CHECK_NEAR(in.rc[2], -1.0f, 1e-6f);   // pitch = ch1
    CHECK_NEAR(in.rc[0], 0.5f, 1e-6f);    // throttle = ch2 = 1500

    // Реальный отчёт classic: TAER переставляет каналы до cal_apply.
    g_sample.layout = HID_LAYOUT_CLASSIC;
    in = make_fc_input(BodyState{}, 2);
    CHECK_NEAR(in.rc[1], -1.0f, 1e-6f);   // roll     ← ch1 = 1000
    CHECK_NEAR(in.rc[2], 0.0f, 1e-6f);    // pitch    ← ch2 = 1500
    CHECK_NEAR(in.rc[0], 1.0f, 1e-6f);    // throttle ← ch0 = 2000
    CHECK_NEAR(in.rc[3], 0.0f, 1e-6f);    // yaw      ← ch3 = 1500
    check_rc_invariants(in.rc);

    hid_set_axis_map(hid_axis_map_default());
    reset_state();
}

} // namespace gate_test

// ── main ─────────────────────────────────────────────────────────────

int main() {
    // 1. CRSF-разбор
    test_crsf_min_len_and_guards();
    test_crsf_raw_invariants();

    // 2. Hot plug
    test_hotplug_selected_index_stale();
    test_hotplug_device_list_overflow();
    test_hotplug_open_failure_retry();
    test_hotplug_event_ring_overflow();
    test_hotplug_owner_lifecycle();
    test_hotplug_null_inputs();
    test_hid_global_api_before_init();

    // 3. Калибровка
    test_cal_nan_inf_all_axes();
    test_cal_min_equals_max();
    test_cal_invert_each_axis();
    test_cal_deadband_boundary();
    test_cal_throttle_separate();
    test_cal_asymmetric_endpoints();
    test_cal_invariants_grid();

    // 4. Захват
    test_capture_window_limits();
    test_capture_clamp_and_full();
    test_capture_empty_and_incomplete();
    test_capture_partial_axes();
    test_capture_min_equals_max();

    // 5. Персистентность
    test_radio_cal_file_roundtrip_and_reset();
    test_radio_cal_file_corruption();
    test_radio_cal_path_and_save_edges();

    // 6. Мастер + hot plug
    test_wizard_disconnect_during_calibration();

    // 7. Гейт
    gate_test::test_gate_closed_uncalibrated();
    gate_test::test_gate_open_calibrated();
    gate_test::test_gate_emulator_passthrough();
    gate_test::test_gate_replay();
    gate_test::test_gate_axis_mapping();
    gate_test::test_gate_invariants();
    gate_test::test_gate_follows_persisted_calibration();

    if (failures) {
        std::printf("test_radio_qa: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_radio_qa: PASS\n");
    return 0;
}
