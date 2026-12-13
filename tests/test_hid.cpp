#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "platform/input_queue.h"
#include "core/ringbuf.h"
#include <cstdio>
#include <cstring>

using namespace fs;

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

// A4-09: разбор 64-байтного CRSF-репорта на синтетическом буфере.
static void test_crsf_parse() {
    u8 rep[64];
    std::memset(rep, 0, sizeof(rep));
    const u16 raw[8] = {2048, 1024, 3072, 0, 4095, 1536, 2560, 2048};
    for (u32 i = 0; i < 8; ++i) put_u16(rep + i * 2, raw[i]);
    put_u16(rep + 16, 0x1234);

    StickSample s{};
    CHECK(hid_parse_crsf_report(rep, 64, 123456, 7, s));
    CHECK(s.t_us == 123456);
    CHECK(s.seq == 7);
    CHECK(s.buttons == 0x1234);
    CHECK(s.ch[0] == 1500);   // центр
    CHECK(s.ch[1] == 2000);   // +1024 → max
    CHECK(s.ch[2] == 1000);   // -1024 → min
    CHECK(s.ch[3] == 2000);   // raw 0 → clamp в max
    CHECK(s.ch[4] == 1000);   // raw 4095 → clamp в min
    CHECK(s.ch[5] == 1750);   // +512 → 3/4 хода
    CHECK(s.ch[6] == 1250);   // -512 → 1/4 хода
    CHECK(s.ch[7] == 1500);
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
    if (failures) {
        std::printf("test_hid: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_hid: PASS\n");
    return 0;
}
