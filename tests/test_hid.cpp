#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "platform/input_queue.h"
#include "core/ringbuf.h"
#include <cstdio>
#include <cstring>

using namespace fs;

// A4-21: ABI v2 документирован: u64 + 16 × i16 + u32 + 3 × u8 + padding = 48.
static_assert(sizeof(StickSample) == 48, "StickSample v2 ABI: 48 bytes");

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFF);
    p[1] = static_cast<u8>(v >> 8);
}

static StickSample sample(u64 t_us) {
    StickSample s{};
    s.t_us = t_us;
    for (u32 i = 0; i < 8; ++i) s.ch[i] = 1500;
    s.seq = static_cast<u8>(t_us & 0xFF);
    return s;
}

// A4-09/A4-19: разбор 64-байтного CRSF-репорта на синтетическом буфере.
// Ось EdgeTX 11-битная: 0..2048, центр 1024 → 1000..2000, центр 1500.
static void test_crsf_parse() {
    u8 rep[64];
    std::memset(rep, 0, sizeof(rep));
    const u16 raw[8] = {2048, 1024, 512, 0, 4095, 1536, 2560, 2048};
    for (u32 i = 0; i < 8; ++i) put_u16(rep + i * 2, raw[i]);
    put_u16(rep + 16, 0x1234);

    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 64, 123456, 7, s));
    CHECK(s.t_us == 123456);
    CHECK(s.seq == 7);
    CHECK(s.buttons == 0x1234);
    CHECK(s.ch[0] == 2000);   // 2048 → max
    CHECK(s.ch[1] == 1500);   // 1024 → центр
    CHECK(s.ch[2] == 1250);   // 512 → 1/4 хода
    CHECK(s.ch[3] == 1000);   // 0 → min
    CHECK(s.ch[4] == 2000);   // 4095 → clamp в max
    CHECK(s.ch[5] == 1750);   // 1536 → 3/4 хода
    CHECK(s.ch[6] == 2000);   // 2560 → clamp в max
    CHECK(s.ch[7] == 2000);
    for (u32 i = 0; i < 8; ++i) CHECK(s.ch[i] >= 1000 && s.ch[i] <= 2000);

    CHECK(!hid_parse_crsf_report(nullptr, 64, 0, 0, s));
    CHECK(!hid_parse_crsf_report(rep, 16, 0, 0, s));   // короче каналов+кнопок
}

// A4-10: SPSC сохраняет порядок и дропает новый образец при переполнении.
static void test_spsc_order_loss() {
    Spsc<StickSample, 4> q;
    for (u64 i = 1; i <= 6; ++i) {
        const bool ok = q.push(sample(i));
        CHECK(ok == (i <= 4));   // 5-й и 6-й дропнуты
    }
    CHECK(q.size() == 4);
    for (u64 i = 1; i <= 4; ++i) {
        StickSample s{};
        CHECK(q.pop(s));
        CHECK(s.t_us == i);      // строгий порядок FIFO
    }
    StickSample s{};
    CHECK(!q.pop(s));
    CHECK(q.size() == 0);
}

// A4-10: popNearest выбирает ближайший к шагу физики образец.
static void test_pop_nearest() {
    InputQueue<8> q;
    StickSample s{};
    CHECK(!q.popNearest(0, s));   // пусто

    q.push(sample(1000));
    q.push(sample(2000));
    q.push(sample(3000));

    CHECK(q.popNearest(1400, s));
    CHECK(s.t_us == 1000);        // 2000 дальше от цели — отложен
    CHECK(q.size() == 2);

    CHECK(q.popNearest(1600, s));
    CHECK(s.t_us == 2000);        // забираем отложенный
    CHECK(q.size() == 1);

    CHECK(q.popNearest(2600, s));
    CHECK(s.t_us == 3000);
    CHECK(!q.popNearest(3000, s));
}

// A4-10: при равном расстоянии побеждает более новый образец.
static void test_pop_nearest_tie() {
    InputQueue<8> q;
    q.push(sample(200));
    q.push(sample(300));
    StickSample s{};
    CHECK(q.popNearest(250, s));
    CHECK(s.t_us == 300);   // |200-250| == |300-250| → новый
}

// A4-10: сильно устаревшие образцы выбрасываются, возвращается свежий.
static void test_pop_nearest_stale() {
    InputQueue<8> q;
    q.push(sample(10));
    q.push(sample(20));
    q.push(sample(30));
    StickSample s{};
    CHECK(q.popNearest(1000, s));
    CHECK(s.t_us == 30);
    CHECK(!q.popNearest(1000, s));
}

// A4-10: порядок выдачи строго возрастает, каждый образец ровно один раз.
static void test_pop_nearest_order() {
    InputQueue<8> q;
    for (u64 i = 0; i < 6; ++i) q.push(sample(500 + i * 100));

    u64 prev = 0;
    u32 got = 0;
    for (u64 t = 400; t <= 1400; t += 50) {
        StickSample s{};
        if (!q.popNearest(t, s)) continue;
        CHECK(s.t_us > prev);
        prev = s.t_us;
        ++got;
    }
    while (true) {
        StickSample s{};
        if (!q.popNearest(2000, s)) break;
        CHECK(s.t_us > prev);
        prev = s.t_us;
        ++got;
    }
    CHECK(got == 6);   // без потерь, без дублей
}

// A4-10: переполнение InputQueue дропает новый образец, старые не теряются.
static void test_input_queue_loss() {
    InputQueue<4> q;
    for (u64 i = 1; i <= 6; ++i) {
        const bool ok = q.push(sample(i * 1000));
        CHECK(ok == (i <= 4));
    }
    for (u64 i = 1; i <= 4; ++i) {
        StickSample s{};
        CHECK(q.popNearest(i * 1000 + 10, s));
        CHECK(s.t_us == i * 1000);
    }
    StickSample s{};
    CHECK(!q.popNearest(9999, s));
}

namespace {

// A4-05: фейковый пульт с заданными timestamp — проверяем реальный путь
// loop.cpp (InputPipeline::pump/pop), не окно и не устройство.
class FakeHid final : public IHid {
public:
    FakeHid(const u64* times, u32 n) : times_(times), n_(n), i_(0), seq_(0) {}
    bool open() override { return true; }
    void close() override {}
    bool poll(StickSample& out) override {
        if (i_ >= n_) return false;
        out = sample(times_[i_++]);
        out.seq = ++seq_;
        return true;
    }
    const char* name() const override { return "fake-hid"; }
private:
    const u64* times_;
    u32 n_, i_;
    u8 seq_;
};

} // namespace

// A4-05: реальный путь главного цикла: pump ограничен за шаг, pop отдаёт
// образцы строго по порядку и ровно один раз.
static void test_pipeline_real_path() {
    InputPipeline<8> p;
    const u64 times[] = {1000, 2000, 3000, 4000, 5000};
    FakeHid hid(times, 5);

    CHECK(p.pump(&hid, 4) == 4);      // за шаг не больше лимита
    StickSample s{};
    CHECK(p.pop(1400, s)); CHECK(s.t_us == 1000);
    CHECK(p.pop(1600, s)); CHECK(s.t_us == 2000);

    CHECK(p.pump(&hid, 4) == 1);      // остался один отчёт
    CHECK(p.pop(2600, s)); CHECK(s.t_us == 3000);
    CHECK(p.pop(3600, s)); CHECK(s.t_us == 4000);
    CHECK(p.pop(4600, s)); CHECK(s.t_us == 5000);
    CHECK(!p.pop(5000, s));           // очередь пуста

    CHECK(p.pump(&hid, 4) == 0);      // устройство молчит
    CHECK(p.pump(nullptr, 4) == 0);   // без пульта конвейер не падает
}

// A4-05: переполнение в реальном пути: новые образцы дропаются, старые
// выдаются по порядку без дублей.
static void test_pipeline_overflow() {
    InputPipeline<4> p;
    const u64 times[] = {100, 200, 300, 400, 500, 600};
    FakeHid hid(times, 6);
    u32 pushed = 0, n = 0;
    while ((n = p.pump(&hid, 4)) > 0) pushed += n;
    CHECK(pushed == 4);               // 5-й и 6-й не влезли

    u32 popped = 0;
    StickSample s{};
    for (u64 t = 100; t <= 400; t += 100) {   // шаг «идёт» вслед за образцами
        CHECK(p.pop(t, s));
        CHECK(s.t_us == t);
        ++popped;
    }
    CHECK(popped == 4);
    CHECK(!p.pop(400, s));
}

// A4-05: ближайший к шагу образец выбирается и в конвейере, а отложенный
// образец не теряется на следующем шаге.
static void test_pipeline_nearest() {
    InputPipeline<8> p;
    const u64 times[] = {1000, 2000, 3000};
    FakeHid hid(times, 3);
    CHECK(p.pump(&hid, 8) == 3);
    StickSample s{};
    CHECK(p.pop(1400, s)); CHECK(s.t_us == 1000);
    CHECK(p.pop(1600, s)); CHECK(s.t_us == 2000);   // был отложен
    CHECK(p.pop(2600, s)); CHECK(s.t_us == 3000);
    CHECK(!p.pop(2600, s));
}

namespace {

// A4-16: фейковый IHid пульта: считает живые экземпляры и open/close,
// чтобы тест ловил утечки и двойные закрытия.
class FakeRadio final : public IHid {
public:
    FakeRadio(u32& live, u32& opens, u32& closes)
        : live_(live), opens_(opens), closes_(closes), opened_(false) {
        ++live_;
    }
    ~FakeRadio() override {
        close();
        --live_;
    }
    bool open() override { opened_ = true; ++opens_; return true; }
    void close() override {
        if (opened_) { opened_ = false; ++closes_; }
    }
    bool poll(StickSample& out) override { out = sample(0); return true; }
    const char* name() const override { return "fake-radio"; }
private:
    u32& live_;
    u32& opens_;
    u32& closes_;
    bool opened_;
};

// A4-16: фейковый платформенный бэкенд: список устройств задаётся тестом,
// реальный пульт и ОС не нужны.
class FakeBackend final : public IHidBackend {
public:
    HidDeviceInfo devices[4];
    u32 count = 0;
    bool hint = false;                 // «ОС сообщила об изменении»
    u32 live = 0, opens = 0, closes = 0;

    u32 enumerate(HidDeviceInfo* out, u32 max) override {
        u32 w = 0;
        for (u32 i = 0; i < count; ++i) {
            if (w < max) out[w++] = devices[i];
        }
        return count;
    }
    IHid* open(u8 index) override {
        (void)index;
        return new FakeRadio(live, opens, closes);
    }
    bool rescan_requested() override {
        const bool h = hint;
        hint = false;
        return h;
    }

    void add(const char* product, const char* serial = "") {
        if (count >= 4) return;
        HidDeviceInfo& d = devices[count++];
        std::memset(&d, 0, sizeof(d));
        d.vid = 0x1209;
        d.pid = 0x4F54;
        std::snprintf(d.product, sizeof(d.product), "%s", product);
        std::snprintf(d.manufacturer, sizeof(d.manufacturer), "RadioMaster");
        std::snprintf(d.serial, sizeof(d.serial), "%s", serial);
    }
    void remove(u32 index) {
        for (u32 i = index; i + 1 < count; ++i) devices[i] = devices[i + 1];
        --count;
    }
};

} // namespace

// A4-16: enumerate сортирует список и нумерует index; max ограничивает
// только запись, а не общее число найденных.
static void test_enumerate_sort() {
    FakeBackend b;
    b.add("Zulu", "s3");
    b.add("Alpha", "s1");
    b.add("Mike", "s2");
    HidHotplug hp(&b);
    HidDeviceInfo list[4];
    CHECK(hp.enumerate(list, 4) == 3);
    CHECK(std::strcmp(list[0].product, "Alpha") == 0);
    CHECK(std::strcmp(list[1].product, "Mike") == 0);
    CHECK(std::strcmp(list[2].product, "Zulu") == 0);
    for (u32 i = 0; i < 3; ++i) CHECK(list[i].index == i);
    CHECK(hp.enumerate(list, 2) == 3);            // всего 3, заполнено 2
    CHECK(std::strcmp(list[1].product, "Mike") == 0);

    // Равные ключи сохраняют исходный порядок (стабильная сортировка).
    FakeBackend t;
    t.add("Same", "first");
    t.add("Same", "second");
    HidHotplug hp2(&t);
    CHECK(hp2.enumerate(list, 4) == 2);
    CHECK(std::strcmp(list[0].serial, "first") == 0);
    CHECK(std::strcmp(list[1].serial, "second") == 0);
}

// A4-16: выбор устройства валидируется по текущему списку и не сбрасывается
// неудачным выбором.
static void test_select_device() {
    FakeBackend b;
    HidHotplug hp(&b);
    CHECK(!hp.select(0));            // список пуст
    b.add("Alpha");
    b.add("Zulu");
    CHECK(hp.select(1));
    CHECK(hp.selected() == 1);
    CHECK(!hp.select(2));            // такого index нет
    CHECK(hp.selected() == 1);
    CHECK(hp.select(0));
    CHECK(hp.selected() == 0);
}

// A4-15: connect → disconnect → reconnect; повторный скан без изменений
// не порождает событий и не переоткрывает устройство.
static void test_hotplug_state_machine() {
    FakeBackend b;
    HidHotplug hp(&b);
    HidDeviceInfo info{};
    CHECK(hp.poll(0, &info) == 0);              // устройств нет
    b.add("Pocket", "S1");
    CHECK(hp.poll(1000000, &info) == HID_EVT_CONNECTED);
    CHECK(std::strcmp(info.product, "Pocket") == 0);
    CHECK(hp.connected());
    CHECK(hp.current() != nullptr);
    CHECK(b.live == 1 && b.opens == 1 && b.closes == 0);

    CHECK(hp.poll(2000000, &info) == 0);        // без изменений
    CHECK(hp.poll(3000000, &info) == 0);
    CHECK(b.opens == 1);                        // повторно не открываем

    b.count = 0;                               // пульт выключили
    CHECK(hp.poll(3500000, &info) == HID_EVT_DISCONNECTED);
    CHECK(std::strcmp(info.product, "Pocket") == 0);   // последнее известное имя
    CHECK(!hp.connected());
    CHECK(hp.current() == nullptr);
    CHECK(b.live == 0 && b.closes == 1);

    b.add("Pocket", "S1");                     // включили снова
    CHECK(hp.poll(4000000, &info) == HID_EVT_CONNECTED);
    CHECK(hp.connected());
    CHECK(b.opens == 2 && b.live == 1);
}

// A4-15: резервный скан не чаще 500 мс; событие ОС (hint) обходит интервал.
static void test_hotplug_scan_interval() {
    FakeBackend b;
    HidHotplug hp(&b);
    HidDeviceInfo info{};
    CHECK(hp.poll(0, &info) == 0);
    b.add("Pocket");
    CHECK(hp.poll(100000, &info) == 0);         // 100 мс после скана — рано
    CHECK(hp.poll(499999, &info) == 0);
    CHECK(hp.poll(500000, &info) == HID_EVT_CONNECTED);

    b.count = 0;
    b.hint = true;                             // WM_DEVICECHANGE / WebHID disconnect
    CHECK(hp.poll(600000, &info) == HID_EVT_DISCONNECTED);
}

// A4-15: на месте одного пульта появился другой: сначала отключение,
// затем подключение (оба события из очереди).
static void test_hotplug_device_replaced() {
    FakeBackend b;
    HidHotplug hp(&b);
    HidDeviceInfo info{};
    b.add("Pocket", "S1");
    CHECK(hp.poll(0, &info) == HID_EVT_CONNECTED);
    b.remove(0);
    b.add("Boxer", "S2");
    CHECK(hp.poll(600000, &info) == HID_EVT_DISCONNECTED);
    CHECK(std::strcmp(info.product, "Pocket") == 0);
    CHECK(hp.poll(600000, &info) == HID_EVT_CONNECTED);
    CHECK(std::strcmp(info.product, "Boxer") == 0);
    CHECK(hp.connected());
    CHECK(b.live == 1 && b.opens == 2 && b.closes == 1);
}

// A4-15: 10 циклов connect/disconnect не оставляют живых IHid и не
// теряют открытия/закрытия.
static void test_hotplug_no_leaks() {
    FakeBackend b;
    HidHotplug hp(&b);
    HidDeviceInfo info{};
    u64 now = 0;
    for (u32 i = 0; i < 10; ++i) {
        b.add("Pocket");
        CHECK(hp.poll(now, &info) == HID_EVT_CONNECTED);
        b.count = 0;
        now += 600000;
        CHECK(hp.poll(now, &info) == HID_EVT_DISCONNECTED);
        now += 600000;
    }
    CHECK(b.live == 0);
    CHECK(b.opens == 10);
    CHECK(b.closes == 10);
    CHECK(!hp.connected());
    CHECK(hp.current() == nullptr);
}

// ── A4-19: классификация каналов и нормализация кнопок ────────────────

// µs → сырая 11-битная ось (обратная к axis_to_us: raw = (us-1000)*2048/1000).
static u16 us_to_raw(i16 us) {
    i32 raw = (static_cast<i32>(us) - 1000) * 2048 / 1000;
    if (raw < 0) raw = 0;
    if (raw > 2048) raw = 2048;
    return static_cast<u16>(raw);
}

// 64-байтный отчёт §6.11 с заданными µs осей и кнопками; обновляет
// классификатор через реальный путь hid_parse_crsf_report.
static StickSample feed_report(const i16 us[8], u16 buttons, u64 t = 0, u8 seq = 0) {
    u8 rep[64];
    std::memset(rep, 0, sizeof(rep));
    for (u32 i = 0; i < 8; ++i) put_u16(rep + i * 2, us_to_raw(us[i]));
    put_u16(rep + 16, buttons);
    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 64, t, seq, s));
    return s;
}

// A4-19: реальный EdgeTX classic report (19 байт): [0..2] кнопки, [3..18] оси.
// 11-битные оси 0..2047 с центром 1024 → 1000..2000 с центром 1500.
static void test_crsf_parse_edgetx_classic() {
    u8 rep[19];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x05;   // CH9 и CH11
    const u16 raw[8] = {1024, 2047, 0, 512, 1536, 1024, 1024, 1024};
    for (u32 i = 0; i < 8; ++i) put_u16(rep + 3 + i * 2, raw[i]);

    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 19, 5, 9, s));
    CHECK(s.t_us == 5);
    CHECK(s.seq == 9);
    CHECK(s.buttons == 0x0005);
    CHECK(s.ch[0] == 1500);   // центр 1024
    CHECK(s.ch[1] == 1999);   // 2047 — логический максимум classic
    CHECK(s.ch[2] == 1000);   // 0 — минимум
    CHECK(s.ch[3] == 1250);   // 512
    CHECK(s.ch[4] == 1750);   // 1536
    CHECK(s.ch[5] == 1500);
    CHECK(s.ch[6] == 1500);
    CHECK(s.ch[7] == 1500);
    for (u32 i = 0; i < 8; ++i) CHECK(s.ch[i] >= 1000 && s.ch[i] <= 2000);

    // A7-12-F02: газ (Z = CH3) не должен протекать в CH5 (Ry). До фикса
    // CH5 собирался как Z_hi | Rx_lo << 8 и реагировал на газ.
    u8 rep2[19];
    std::memcpy(rep2, rep, sizeof(rep));
    put_u16(rep2 + 3 + 2 * 2, 0);   // Z = 0
    StickSample t{};
    CHECK(hid_parse_crsf_report(rep2, 19, 6, 10, t));
    CHECK(t.ch[2] == 1000);
    CHECK(t.ch[4] == s.ch[4]);
}

// A4-19: 16 каналов и порядок: CH1..CH8 из осей, CH9..CH16 из битов кнопок.
static void test_channel_map_16() {
    hid_channels_reset();
    const i16 us[8] = {1000, 1200, 1400, 1600, 1800, 2000, 1500, 1500};
    const StickSample s = feed_report(us, 0x00A5);

    CHECK(hid_channel_count() == 16);
    for (u32 i = 0; i < 8; ++i)
        CHECK(hid_channel_info(i).value == static_cast<u16>(s.ch[i]));
    for (u32 i = 0; i < 8; ++i) {
        const bool on = ((0x00A5u >> i) & 1u) != 0;
        CHECK(hid_channel_info(8 + i).value == (on ? 2000 : 1000));
        CHECK(hid_channel_info(8 + i).type == HID_CH_MOMENTARY);
        CHECK(hid_channel_info(8 + i).pressed == on);
    }
}

// A4-19: трёхпозиционный тумблер на CH5 с шумом: тип switch, pressed только
// на краях.
static void test_channel_switch3() {
    hid_channels_reset();
    i16 us[8] = {1500, 1500, 1000, 1500, 1500, 1500, 1500, 1500};
    const i16 pos[3] = {1000, 1500, 2000};
    for (u32 n = 0; n < 96; ++n) {
        us[4] = static_cast<i16>(pos[n % 3] + ((n & 1u) ? 10 : -10));
        feed_report(us, 0);
    }
    CHECK(hid_channel_info(4).type == HID_CH_SWITCH_3);
    CHECK(hid_channel_info(4).distinct >= 3);
    CHECK(hid_channel_info(4).min_seen <= 1000);
    CHECK(hid_channel_info(4).max_seen >= 2000);

    us[4] = 2000; feed_report(us, 0);
    CHECK(hid_channel_info(4).pressed);
    us[4] = 1500; feed_report(us, 0);
    CHECK(!hid_channel_info(4).pressed);   // центр — не нажат
    us[4] = 1000; feed_report(us, 0);
    CHECK(hid_channel_info(4).pressed);    // оба края активны
}

// A4-19: 2-позиционный тумблер против momentary в обеих полярностях.
// У momentary при нажатии значение может быть и 1000, и 2000.
static void test_channel_switch2_momentary() {
    hid_channels_reset();
    i16 us[8] = {1500, 1500, 1000, 1500, 1500, 1500, 1500, 1500};
    for (u32 n = 0; n < 128; ++n) {
        us[5] = (n < 64) ? 1000 : 2000;   // CH6: 2-поз., поровну в концах
        us[6] = (n < 120) ? 2000 : 1000;  // CH7: momentary, покой 2000
        us[7] = (n < 120) ? 1000 : 2000;  // CH8: momentary, покой 1000
        feed_report(us, 0);
    }
    CHECK(hid_channel_info(5).type == HID_CH_SWITCH_2);
    CHECK(hid_channel_info(6).type == HID_CH_MOMENTARY);
    CHECK(hid_channel_info(7).type == HID_CH_MOMENTARY);
    CHECK(hid_channel_info(6).pressed);   // сейчас 1000, покой 2000
    CHECK(hid_channel_info(7).pressed);   // сейчас 2000, покой 1000
    CHECK(hid_channel_info(5).pressed);   // 2-поз.: верх = on

    us[6] = 2000;   // отпустили
    us[7] = 1000;
    feed_report(us, 0);
    CHECK(!hid_channel_info(6).pressed);
    CHECK(!hid_channel_info(7).pressed);
}

// A4-19: шум вокруг концов тумблера не делает его пропорциональным каналом.
static void test_channel_noise_not_axis() {
    hid_channels_reset();
    i16 us[8] = {1500, 1500, 1000, 1500, 1500, 1500, 1500, 1500};
    for (u32 n = 0; n < 160; ++n) {
        us[5] = static_cast<i16>((((n / 2) & 1u) ? 2000 : 1000) +
                                 ((n & 1u) ? 15 : -15));
        feed_report(us, 0);
    }
    const HidChType t = hid_channel_info(5).type;
    CHECK(t == HID_CH_SWITCH_2 || t == HID_CH_MOMENTARY);
    CHECK(t != HID_CH_PROPORTIONAL);

    // Плавный ход стика по диапазону — наоборот, ось.
    hid_channels_reset();
    for (u32 n = 0; n < 128; ++n) {
        us[0] = static_cast<i16>(1000 + static_cast<i16>(n) * 8);
        feed_report(us, 0);
    }
    CHECK(hid_channel_info(0).type == HID_CH_PROPORTIONAL);
}

// A4-19: reset чистит историю; индексы за границей безопасны.
static void test_channels_reset_bounds() {
    i16 us[8] = {1000, 1500, 1500, 1500, 1500, 1500, 1500, 1500};
    feed_report(us, 0x0001);
    hid_channels_reset();
    CHECK(hid_channel_count() == 16);
    for (u32 i = 0; i < 16; ++i) {
        const HidChannelInfo& c = hid_channel_info(i);
        CHECK(c.value == 0);
        CHECK(c.min_seen == 0 && c.max_seen == 0);
        CHECK(c.distinct == 0);
        CHECK(c.type == HID_CH_UNKNOWN);
        CHECK(!c.pressed);
    }
    CHECK(hid_channel_info(16).type == HID_CH_UNKNOWN);
    CHECK(hid_channel_info(100000).value == 0);
}

// ── A4-21: StickSample v2, раскладки, axis mapping ────────────────────

// Classic 19 байт: 24 кнопки (3 байта) больше не обрезаются до u16, а
// логические CH9..CH16 = младшие 8 бит кнопок.
static void test_v2_classic_buttons24() {
    hid_channels_reset();
    u8 rep[19];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x01;   // кнопка 0 → CH9
    rep[1] = 0x02;   // кнопка 8 → CH17
    rep[2] = 0x80;   // кнопка 23 → CH32
    for (u32 i = 0; i < 8; ++i) put_u16(rep + 3 + i * 2, 1024);

    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 19, 11, 12, s));
    CHECK(s.buttons == 0x800201u);    // третий байт сохранён
    CHECK(s.axis_count == 8);
    CHECK(s.layout == HID_LAYOUT_CLASSIC);
    CHECK(s.t_us == 11 && s.seq == 12);
    for (u32 i = 0; i < 16; ++i) CHECK(s.ch[i] == 1500);   // центр 1024
    // CH9 = bit0 = 1, CH10 = bit1 = 0.
    CHECK(hid_channel_info(8).value == 2000);
    CHECK(hid_channel_info(9).value == 1000);
    CHECK(hid_channel_info(15).value == 1000);
    // Дамп (F3 в игре) не падает на заполненной истории: smoke.
    hid_dump_channels();
}

// Advanced N=4 с report ID-префиксом: оси по N*2, кнопки сразу после них.
static void test_v2_advanced_n_prefix() {
    u8 rep[16];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x01;   // report ID: Windows/Linux отдают его первым байтом
    const u16 raw[4] = {0, 1024, 2048, 1536};
    for (u32 i = 0; i < 4; ++i) put_u16(rep + 1 + i * 2, raw[i]);
    rep[9] = 0x0A; rep[10] = 0x00;
    HidReportDesc desc = {HID_LAYOUT_ADVANCED, 4, 2, 1};
    StickSample s{};
    CHECK(hid_parse_report(rep, 11, desc, 7, 8, s));
    CHECK(s.ch[0] == 1000 && s.ch[1] == 1500);
    CHECK(s.ch[2] == 2000 && s.ch[3] == 1750);
    CHECK(s.ch[4] == 1500 && s.ch[15] == 1500);
    CHECK(s.buttons == 0x000A);
    CHECK(s.axis_count == 4 && s.layout == HID_LAYOUT_ADVANCED);
    CHECK(s.t_us == 7 && s.seq == 8);

    // Короткий отчёт под этот дескриптор отвергается, out не меняется.
    StickSample keep{};
    keep.ch[0] = 1234;
    CHECK(!hid_parse_report(rep, 8, desc, 0, 0, keep));   // префикс + 7 байт < 4 осей
    CHECK(keep.ch[0] == 1234);
}

// Classic с report ID-префиксом: 20 байт = ID + 19 байт classic.
static void test_v2_classic_prefix() {
    u8 rep[20];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x02;        // report ID
    rep[1] = 0x05;        // кнопки CH9/CH11
    put_u16(rep + 4, 1024);   // X после префикса: 1 + 3
    put_u16(rep + 6, 2048);   // Y
    HidReportDesc desc = {HID_LAYOUT_CLASSIC, 8, 3, 1};
    StickSample s{};
    CHECK(hid_parse_report(rep, 20, desc, 0, 0, s));
    CHECK(s.buttons == 0x000005u);
    CHECK(s.ch[0] == 1500);
    CHECK(s.ch[1] == 2000);
    CHECK(s.layout == HID_LAYOUT_CLASSIC && s.axis_count == 8);
}

// A4-21: полный путь осей classic-отчёта. Правый стик (X,Y) → ch[0]/ch[1],
// левый (Z,Rx) → ch[2]/ch[3]: до mapping левый стик в отчёте есть, значит
// «не виден» он не из-за разбора.
static void test_v2_sticks_path() {
    u8 rep[19];
    std::memset(rep, 0, sizeof(rep));
    put_u16(rep + 3 + 0 * 2, 0);      // X  — правый H
    put_u16(rep + 3 + 1 * 2, 2048);   // Y  — правый V
    put_u16(rep + 3 + 2 * 2, 1024);   // Z  — левый V (газ)
    put_u16(rep + 3 + 3 * 2, 1536);   // Rx — левый H (yaw)
    for (u32 i = 4; i < 8; ++i) put_u16(rep + 3 + i * 2, 1024);

    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 19, 0, 0, s));
    CHECK(s.ch[0] == 1000);   // правый H
    CHECK(s.ch[1] == 2000);   // правый V
    CHECK(s.ch[2] == 1500);   // левый V
    CHECK(s.ch[3] == 1750);   // левый H

    // TAER: CH1=Throttle, CH2=Aileron, CH3=Elevator, CH4=Rudder.
    // Mapping сохраняет все четыре оси, включая левый стик.
    HidAxisMap taer = {{1, 2, 0, 3}};
    StickSample out{};
    CHECK(hid_axis_map_apply(taer, s, out));
    CHECK(out.ch[2] == s.ch[0]);   // throttle ← CH1
    CHECK(out.ch[3] == s.ch[3]);   // yaw      ← CH4
    CHECK(out.ch[0] == s.ch[1]);   // roll     ← CH2
    CHECK(out.ch[1] == s.ch[2]);   // pitch    ← CH3
}

// A4-21: axis mapping валидируется и не портит семпл при ошибке.
static void test_v2_axis_map() {
    const HidAxisMap def = hid_axis_map_default();
    CHECK(def.source_ch[0] == 0 && def.source_ch[1] == 1 &&
          def.source_ch[2] == 2 && def.source_ch[3] == 3);
    CHECK(hid_axis_map_valid(def));

    StickSample in{};
    for (u32 i = 0; i < 16; ++i) in.ch[i] = static_cast<i16>(1100 + i * 10);
    in.buttons = 0x123456; in.layout = HID_LAYOUT_CLASSIC; in.axis_count = 8;
    StickSample out{};
    CHECK(hid_axis_map_apply(def, in, out));
    for (u32 i = 0; i < 16; ++i) CHECK(out.ch[i] == in.ch[i]);

    const HidAxisMap bad = {{0, 0, 2, 3}};   // дубль канала
    CHECK(!hid_axis_map_valid(bad));
    CHECK(!hid_axis_map_apply(bad, in, out));
    CHECK(out.ch[1] == in.ch[1]);            // невалидный → тождественно
    const HidAxisMap bad2 = {{0, 1, 2, 16}}; // индекс за границей
    CHECK(!hid_axis_map_valid(bad2));

    hid_set_axis_map(HidAxisMap{{1, 2, 0, 3}});
    CHECK(hid_axis_map().source_ch[0] == 1);
    hid_set_axis_map(bad);                  // невалидный игнорируется
    CHECK(hid_axis_map().source_ch[0] == 1);
    hid_set_axis_map(def);
}

// A4-21: HID report descriptor → раскладка. Classic EdgeTX: кнопки (24)
// объявлены до 8 осей; advanced: N осей до кнопок; Report ID → префикс.
static void test_v2_descriptor() {
    // Реальный HID_JOYSTICK_ClassicReportDesc EdgeTX (usb_joystick.cpp).
    static const u8 classic[] = {
        0x05,0x01, 0x09,0x05, 0xa1,0x01, 0xa1,0x00,
        0x05,0x09, 0x19,0x01, 0x29,0x18, 0x15,0x00, 0x25,0x01,
        0x95,0x18, 0x75,0x01, 0x81,0x02,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x09,0x34, 0x09,0x35, 0x09,0x36, 0x09,0x37,
        0x16,0x00,0x00, 0x26,0xFF,0x07, 0x75,0x10, 0x95,0x08, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(classic, sizeof(classic), d));
    CHECK(d.layout == HID_LAYOUT_CLASSIC);
    CHECK(d.axis_count == 8);
    CHECK(d.button_bytes == 3);
    CHECK(d.prefix_bytes == 0);

    // Advanced в духе EdgeTX: 4 оси, затем 16 кнопок + padding + батарея.
    static const u8 advanced[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x00, 0x26,0x00,0x08, 0x75,0x10, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,
        0x75,0x01, 0x95,0x10, 0x81,0x03,
        0x05,0x06, 0x09,0x20, 0x15,0x00, 0x25,0x64,
        0x75,0x08, 0x95,0x01, 0x81,0x02,
        0xc0, 0xc0
    };
    CHECK(hid_parse_report_descriptor(advanced, sizeof(advanced), d));
    CHECK(d.layout == HID_LAYOUT_ADVANCED);
    CHECK(d.axis_count == 4);
    CHECK(d.button_bytes == 2);
    CHECK(d.prefix_bytes == 0);

    // Тот же advanced с Report ID: префикс на Windows/Linux.
    u8 with_id[sizeof(advanced) + 2];
    std::memcpy(with_id, advanced, 8);
    with_id[8] = 0x85; with_id[9] = 0x01;
    std::memcpy(with_id + 10, advanced + 8, sizeof(advanced) - 8);
    CHECK(hid_parse_report_descriptor(with_id, sizeof(with_id), d));
    CHECK(d.prefix_bytes == 1);
    CHECK(d.layout == HID_LAYOUT_ADVANCED);
    CHECK(d.axis_count == 4);

    // Мусор/пусто → отказ.
    CHECK(!hid_parse_report_descriptor(nullptr, 10, d));
    const u8 junk[] = {0x05, 0x01, 0xc0};
    CHECK(!hid_parse_report_descriptor(junk, sizeof(junk), d));
}

// ── A4-22: descriptor-driven нормализация осей ────────────────────────
//
// Сырые оси пульта могут быть 11-битными (EdgeTX), 12-битными, 16-битными
// unsigned/signed или в нестандартном диапазоне. Разбор должен брать
// Logical Minimum/Maximum, Report Size/Count и битовую упаковку из HID
// report descriptor, а не жёстко трактовать u16 как 11-бит EdgeTX.

// Упаковка значения в битовое поле отчёта (LSB-first, как HID).
static void put_bits(u8* buf, u32 bit_off, u32 bits, u32 val) {
    for (u32 b = 0; b < bits; ++b) {
        const u32 pos = bit_off + b;
        if (b < 32 && ((val >> b) & 1u))
            buf[pos >> 3] |= static_cast<u8>(1u << (pos & 7));
    }
}

// Разбор дескриптора + отчёта через публичный API (descriptor-driven).
static bool parse_desc_and_report(const u8* desc, u32 desc_len,
                                  const u8* rep, u32 rep_len, StickSample& out) {
    HidReportDesc d{};
    if (!hid_parse_report_descriptor(desc, desc_len, d)) return false;
    return hid_parse_report(rep, rep_len, d, 42, 7, out);
}

// A4-22: реальный EdgeTX classic descriptor (кнопки 24 бита, затем 8×16-бит
// осей 0..2047): регрессия — центр 1024 → 1500, края 1000/2000, кнопки,
// расположение осей со смещения 24 бит (после 3 байт кнопок).
static void test_a4_22_desc_classic_edgetx() {
    static const u8 classic[] = {
        0x05,0x01, 0x09,0x05, 0xa1,0x01, 0xa1,0x00,
        0x05,0x09, 0x19,0x01, 0x29,0x18, 0x15,0x00, 0x25,0x01,
        0x95,0x18, 0x75,0x01, 0x81,0x02,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x09,0x34, 0x09,0x35, 0x09,0x36, 0x09,0x37,
        0x16,0x00,0x00, 0x26,0xFF,0x07, 0x75,0x10, 0x95,0x08, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(classic, sizeof(classic), d));
    CHECK(d.layout == HID_LAYOUT_CLASSIC);
    CHECK(d.axis_count == 8);
    CHECK(d.button_bytes == 3);
    CHECK(d.prefix_bytes == 0);
    // A4-22: поля диапазонов/упаковки заполнены из дескриптора.
    CHECK(d.axis_specs == 8);
    CHECK(d.button_bit_offset == 0 && d.button_bit_size == 24);
    for (u32 i = 0; i < 8; ++i) {
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 2047);
        CHECK(d.axis[i].bit_size == 16);
        CHECK(d.axis[i].bit_offset == 24 + i * 16);
        CHECK((d.axis[i].flags & HID_AXIS_SIGNED) == 0);
    }

    u8 rep[19];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x05;   // CH9 и CH11
    const u16 raw[8] = {1024, 2047, 0, 512, 1536, 2048, 1024, 1024};
    for (u32 i = 0; i < 8; ++i) put_u16(rep + 3 + i * 2, raw[i]);

    StickSample s{};
    CHECK(hid_parse_report(rep, 19, d, 42, 7, s));
    CHECK(s.buttons == 0x0005);
    CHECK(s.ch[0] == 1500);   // центр 1024 → 1500
    CHECK(s.ch[1] == 2000);   // 2047 = logical max → 2000
    CHECK(s.ch[2] == 1000);   // 0 → 1000
    CHECK(s.ch[3] == 1250);   // 512
    CHECK(s.ch[4] == 1750);   // 1536
    CHECK(s.ch[5] == 2000);   // 2048 сверх logical max → clamp 2000
    CHECK(s.layout == HID_LAYOUT_CLASSIC && s.axis_count == 8);

    // Регрессия AUTO (без дескриптора): 19 байт остаются 11-бит classic.
    hid_set_report_desc(hid_report_desc_default());
    StickSample a{};
    CHECK(hid_parse_crsf_report(rep, 19, 1, 2, a));
    CHECK(a.ch[0] == 1500);
    CHECK(a.ch[1] == 1999);   // classic AUTO: 2047 → 1999
    CHECK(a.ch[5] == 2000);   // clamp 2048
}

// A4-22: 16-бит unsigned оси (0..65535), логические min/max 4-байтным
// item'ом и size=0 (0x14 = logical min 0 без данных).
static void test_a4_22_desc_u16_unsigned() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x14,                          // logical min 0 (item size 0)
        0x27,0xFF,0xFF,0x00,0x00,      // logical max 65535 (4 bytes)
        0x75,0x10, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.layout == HID_LAYOUT_ADVANCED);
    CHECK(d.axis_count == 4 && d.button_bytes == 2 && d.prefix_bytes == 0);
    CHECK(d.axis_specs == 4);
    CHECK(d.button_bit_offset == 64 && d.button_bit_size == 16);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 65535);
        CHECK(d.axis[i].bit_size == 16 && d.axis[i].bit_offset == i * 16);
        CHECK((d.axis[i].flags & HID_AXIS_SIGNED) == 0);
    }

    u8 rep[10];
    std::memset(rep, 0, sizeof(rep));
    const u16 raw[4] = {0, 32768, 65535, 16384};
    for (u32 i = 0; i < 4; ++i) put_u16(rep + i * 2, raw[i]);
    rep[8] = 0x0A; rep[9] = 0x00;

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.t_us == 42 && s.seq == 7);
    CHECK(s.ch[0] == 1000);
    CHECK(s.ch[1] >= 1498 && s.ch[1] <= 1502);   // 32768 → ~1500
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1250);                      // 16384 → 1250
    CHECK(s.buttons == 0x000A);
    CHECK(s.axis_count == 4 && s.layout == HID_LAYOUT_ADVANCED);

    // Слишком короткий отчёт под дескриптор отвергается, out не меняется.
    StickSample keep{};
    keep.ch[0] = 1234;
    CHECK(!parse_desc_and_report(desc, sizeof(desc), rep, 5, keep));
    CHECK(keep.ch[0] == 1234);
}

// A4-22: 16-бит signed оси (logical min -32768, max 32767): знак учитывается,
// 0 → 1500, -32768 → 1000, 32767 → 2000.
static void test_a4_22_desc_i16_signed() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x16,0x00,0x80,                // logical min -32768 (signed 2 байта)
        0x26,0xFF,0x7F,                // logical max 32767
        0x75,0x10, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x08, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x08, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.layout == HID_LAYOUT_ADVANCED && d.axis_count == 4 && d.button_bytes == 1);
    CHECK(d.axis_specs == 4);
    CHECK(d.signed_mask == 0x0Fu);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == -32768 && d.axis[i].max == 32767);
        CHECK(d.axis[i].bit_size == 16);
        CHECK((d.axis[i].flags & HID_AXIS_SIGNED) != 0);
    }

    u8 rep[9];
    std::memset(rep, 0, sizeof(rep));
    const i16 raw[4] = {-32768, 0, 32767, 16384};
    for (u32 i = 0; i < 4; ++i)
        put_u16(rep + i * 2, static_cast<u16>(raw[i]));
    rep[8] = 0x03;

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.ch[0] == 1000);   // -32768 → min
    CHECK(s.ch[1] == 1500);   // 0 → центр
    CHECK(s.ch[2] == 2000);   // 32767 → max
    CHECK(s.ch[3] == 1750);   // 16384 → 3/4
    CHECK(s.buttons == 0x03);
    CHECK(s.axis_count == 4 && s.layout == HID_LAYOUT_ADVANCED);
}

// A4-22: 12-битные оси (0..4095), упакованные подряд (смещения 0,12,24,36),
// кнопки после осей на бите 48.
static void test_a4_22_desc_u12_packed() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x00, 0x26,0xFF,0x0F,      // logical min 0, max 4095
        0x75,0x0C, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x08, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x08, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.layout == HID_LAYOUT_ADVANCED && d.axis_count == 4);
    CHECK(d.axis_specs == 4);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 4095);
        CHECK(d.axis[i].bit_size == 12);
        CHECK(d.axis[i].bit_offset == i * 12);
        CHECK((d.axis[i].flags & HID_AXIS_SIGNED) == 0);
    }
    CHECK(d.button_bit_offset == 48 && d.button_bit_size == 8);

    u8 rep[7];
    std::memset(rep, 0, sizeof(rep));
    put_bits(rep, 0, 12, 0);
    put_bits(rep, 12, 12, 2048);
    put_bits(rep, 24, 12, 4095);
    put_bits(rep, 36, 12, 1024);
    put_bits(rep, 48, 8, 0x05);

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.ch[0] == 1000);
    CHECK(s.ch[1] >= 1498 && s.ch[1] <= 1502);   // 2048 → 1500 ± 2
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1250);                      // 1024 → 1250
    CHECK(s.buttons == 0x05);
}

// A4-22: нестепенной диапазон 0..1000 (10 бит, центр 500), кнопки после осей.
static void test_a4_22_desc_nonpow2_range() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x00, 0x26,0xE8,0x03,      // logical min 0, max 1000
        0x75,0x0A, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x08, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x08, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.axis_specs == 4 && d.axis_count == 4);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 1000);
        CHECK(d.axis[i].bit_size == 10 && d.axis[i].bit_offset == i * 10);
    }

    u8 rep[6];
    std::memset(rep, 0, sizeof(rep));
    put_bits(rep, 0, 10, 0);
    put_bits(rep, 10, 10, 500);
    put_bits(rep, 20, 10, 1000);
    put_bits(rep, 30, 10, 250);
    put_bits(rep, 40, 8, 0x02);

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.ch[0] == 1000);
    CHECK(s.ch[1] == 1500);   // центр 500 → 1500
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1250);   // 250
    CHECK(s.buttons == 0x02);
}

// A4-22: знаковый узкий диапазон -100..100 (8 бит, min отрицательный —
// 1-байтный item со знаком), значение подписано через two's complement.
static void test_a4_22_desc_signed_narrow_range() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x9C,      // logical min -100 (0x9C как i8)
        0x25,0x64,      // logical max 100 (signed, т.к. min < 0)
        0x75,0x08, 0x95,0x04, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.axis_specs == 4 && d.axis_count == 4);
    CHECK(d.signed_mask == 0x0Fu);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == -100 && d.axis[i].max == 100);
        CHECK(d.axis[i].bit_size == 8 && d.axis[i].bit_offset == i * 8);
        CHECK((d.axis[i].flags & HID_AXIS_SIGNED) != 0);
    }

    u8 rep[4];
    rep[0] = static_cast<u8>(-100);
    rep[1] = 0;
    rep[2] = 100;
    rep[3] = 50;

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.ch[0] == 1000);   // -100
    CHECK(s.ch[1] == 1500);   // 0
    CHECK(s.ch[2] == 2000);   // 100
    CHECK(s.ch[3] == 1750);   // 50
}

// A4-22: report ID prefix и поле кнопок после осей; диапазон 0..4095,
// записанный 16-битными полями (не 11-битная шкала).
static void test_a4_22_desc_prefix_buttons_after() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x85,0x01,                      // report ID 1 → prefix_bytes = 1
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x00, 0x26,0xFF,0x0F,      // logical min 0, max 4095
        0x75,0x10, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.prefix_bytes == 1);
    CHECK(d.layout == HID_LAYOUT_ADVANCED && d.axis_count == 4 && d.button_bytes == 2);
    CHECK(d.axis_specs == 4);
    CHECK(d.button_bit_offset == 64 && d.button_bit_size == 16);
    for (u32 i = 0; i < 4; ++i)
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 4095 && d.axis[i].bit_size == 16);

    u8 rep[11];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0x01;   // report ID
    put_u16(rep + 1, 0);
    put_u16(rep + 3, 2048);
    put_u16(rep + 5, 4095);
    put_u16(rep + 7, 1024);
    rep[9] = 0x34; rep[10] = 0x12;

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.ch[0] == 1000);
    CHECK(s.ch[1] >= 1498 && s.ch[1] <= 1502);
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1250);
    CHECK(s.buttons == 0x1234);
    CHECK(s.layout == HID_LAYOUT_ADVANCED && s.axis_count == 4);
}

// A4-22: несколько осей в одном отчёте, constant padding между кнопками и
// осями: битовые смещения осей сдвинуты на 8 бит, padding не считается
// полем и не ломает порядок полей (buttons-first → classic).
static void test_a4_22_desc_padding_packed() {
    static const u8 desc[] = {
        0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x09,0x01, 0xa1,0x00,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,      // 16 кнопок: биты 0..15
        0x75,0x08, 0x95,0x01, 0x81,0x03,      // padding 8 бит: биты 16..23
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33,
        0x15,0x00, 0x26,0xFF,0x03,            // logical min 0, max 1023
        0x75,0x10, 0x95,0x04, 0x81,0x02,      // 4 оси: биты 24..87
        0xc0, 0xc0
    };
    HidReportDesc d{};
    CHECK(hid_parse_report_descriptor(desc, sizeof(desc), d));
    CHECK(d.layout == HID_LAYOUT_CLASSIC && d.axis_count == 4 && d.button_bytes == 2);
    CHECK(d.axis_specs == 4);
    CHECK(d.button_bit_offset == 0 && d.button_bit_size == 16);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(d.axis[i].min == 0 && d.axis[i].max == 1023);
        CHECK(d.axis[i].bit_size == 16 && d.axis[i].bit_offset == 24 + i * 16);
    }

    u8 rep[11];
    std::memset(rep, 0, sizeof(rep));
    rep[0] = 0xA5; rep[1] = 0x00;   // кнопки
    rep[2] = 0x00;                  // padding
    put_u16(rep + 3, 0);
    put_u16(rep + 5, 512);
    put_u16(rep + 7, 1023);
    put_u16(rep + 9, 256);

    StickSample s{};
    CHECK(parse_desc_and_report(desc, sizeof(desc), rep, sizeof(rep), s));
    CHECK(s.buttons == 0x00A5);
    CHECK(s.ch[0] == 1000);
    CHECK(s.ch[1] >= 1498 && s.ch[1] <= 1502);   // 512 → ~1500
    CHECK(s.ch[2] == 2000);
    CHECK(s.ch[3] == 1250);                      // 256 → 1250
    CHECK(s.layout == HID_LAYOUT_CLASSIC && s.axis_count == 4);
}

// A4-22: дефолтный дескриптор (AUTO) остаётся пустым по specs.
static void test_a4_22_default_desc_compat() {
    const HidReportDesc d = hid_report_desc_default();
    CHECK(d.layout == HID_LAYOUT_UNKNOWN);
    CHECK(d.axis_count == 0 && d.button_bytes == 0 && d.prefix_bytes == 0);
    CHECK(d.axis_specs == 0);
    CHECK(d.signed_mask == 0);
    CHECK(d.button_bit_offset == 0 && d.button_bit_size == 0);
}

int main() {
    test_crsf_parse();
    test_spsc_order_loss();
    test_pop_nearest();
    test_pop_nearest_tie();
    test_pop_nearest_stale();
    test_pop_nearest_order();
    test_input_queue_loss();
    test_pipeline_real_path();
    test_pipeline_overflow();
    test_pipeline_nearest();
    test_enumerate_sort();
    test_select_device();
    test_hotplug_state_machine();
    test_hotplug_scan_interval();
    test_hotplug_device_replaced();
    test_hotplug_no_leaks();
    test_crsf_parse_edgetx_classic();
    test_channel_map_16();
    test_channel_switch3();
    test_channel_switch2_momentary();
    test_channel_noise_not_axis();
    test_channels_reset_bounds();
    test_v2_classic_buttons24();
    test_v2_advanced_n_prefix();
    test_v2_classic_prefix();
    test_v2_sticks_path();
    test_v2_axis_map();
    test_v2_descriptor();
    test_a4_22_desc_classic_edgetx();
    test_a4_22_desc_u16_unsigned();
    test_a4_22_desc_i16_signed();
    test_a4_22_desc_u12_packed();
    test_a4_22_desc_nonpow2_range();
    test_a4_22_desc_signed_narrow_range();
    test_a4_22_desc_prefix_buttons_after();
    test_a4_22_desc_padding_packed();
    test_a4_22_default_desc_compat();
    if (failures) {
        std::printf("test_hid: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_hid: PASS\n");
    return 0;
}
