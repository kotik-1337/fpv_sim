#include "platform/hid.h"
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

int main() {
    test_crsf_parse();
    test_spsc_order_loss();
    test_pop_nearest();
    test_pop_nearest_tie();
    test_pop_nearest_stale();
    test_pop_nearest_order();
    test_input_queue_loss();
    if (failures) {
        std::printf("test_hid: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_hid: PASS\n");
    return 0;
}
