#include "sim/replay.h"
#include "core/constants.h"
#include "core/rng.h"
#include "fc/fc_api.h"
#include "physics/physics.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Фиксированные буферы (BSS): запись/чтение без heap.
static u8 g_rec[REPLAY_BYTES_MAX];
static u8 g_copy[REPLAY_BYTES_MAX];

static StickSample make_sample(u32 seed, u32 tick, i16 throttle_bias = 0) {
    Rng32 rng(seed * 2654435761u + tick / 8u);
    StickSample s{};
    s.t_us = static_cast<u64>(tick) * 1000ull;
    s.ch[0] = static_cast<i16>(1500 + rng.range_i(-400, 400));   // roll
    s.ch[1] = static_cast<i16>(1500 + rng.range_i(-300, 300));   // pitch
    s.ch[2] = static_cast<i16>(1000 + rng.range_i(0, 700) + throttle_bias); // throttle
    s.ch[3] = static_cast<i16>(1500 + rng.range_i(-200, 200));   // yaw
    for (u32 i = 4; i < 8; ++i) s.ch[i] = 1500;
    s.buttons = static_cast<u16>(tick & 3u);
    s.seq = static_cast<u8>(tick);
    return s;
}

// Один тик конвейера вход → FC → физика (порядок как в sim/loop.cpp).
static void sim_tick(const StickSample& s, bool armed, u32 tick) {
    const BodyState& st = phys_state();
    FCInput in{};
    in.gyro[0] = st.w.x;
    in.gyro[1] = st.w.y;
    in.gyro[2] = st.w.z;
    in.rc[0] = static_cast<f32>(s.ch[2] - 1000) / 1000.0f;  // throttle
    in.rc[1] = static_cast<f32>(s.ch[0] - 1500) / 500.0f;   // roll
    in.rc[2] = static_cast<f32>(s.ch[1] - 1500) / 500.0f;   // pitch
    in.rc[3] = static_cast<f32>(s.ch[3] - 1500) / 500.0f;   // yaw
    in.vbat = st.vbat;
    for (u32 i = 0; i < 4; ++i) in.rpm[i] = st.motor[i].rpm();
    in.armed = armed ? 1u : 0u;
    in.tick = tick;

    FCOutput out{};
    for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
    if (!armed) for (u32 k = 0; k < 4; ++k) out.motor[k] = 0.0f;
    phys_step(out, PHYS_DT);
}

static void sim_init() {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0.0f, 0.0f, 1.0f}, Quat{1.0f, 0.0f, 0.0f, 0.0f});
}

struct RunResult {
    u64 state_hash;
    u64 timeline_hash;
    u32 bytes;
    u32 frames;
};

// Прогон N тиков с записью в g_rec; возвращает хэш состояния и записи.
static RunResult record_run(u32 seed, u32 ticks, i16 throttle_bias = 0) {
    ReplayRecorder rec;
    CHECK(replay_record_begin(rec, g_rec, sizeof(g_rec), seed, 0));
    sim_init();
    for (u32 t = 0; t < ticks; ++t) {
        const StickSample s = make_sample(seed, t, throttle_bias);
        const bool armed = t > 50;
        CHECK(replay_record_sample(rec, t, s, armed, false));
        sim_tick(s, armed, t);
    }
    RunResult r{replay_state_hash(), 0, 0, 0};
    CHECK(replay_record_end(rec));
    r.timeline_hash = replay_record_hash(rec);
    r.bytes = replay_record_bytes(rec);
    r.frames = replay_record_frames(rec);
    return r;
}

// Воспроизведение N тиков из data и хэш конечного состояния.
static u64 play_run(const u8* data, u32 size, u32 ticks, u32 expect_seed) {
    ReplayPlayer pl;
    CHECK(replay_play_begin(pl, data, size));
    CHECK(replay_play_seed(pl) == expect_seed);
    CHECK(replay_play_frames(pl) == ticks);
    sim_init();
    StickSample s{};
    bool armed = false;
    for (u32 t = 0; t < ticks; ++t) {
        bool reset = false;
        replay_play_tick(pl, t, s, armed, reset);
        CHECK(!reset);
        sim_tick(s, armed, t);
    }
    CHECK(replay_play_done(pl));
    return replay_state_hash();
}

static void test_roundtrip() {
    const u32 TICKS = 1500;
    const RunResult a = record_run(1234, TICKS);
    CHECK(a.frames == TICKS);
    CHECK(a.bytes == REPLAY_HEADER_SIZE + TICKS * REPLAY_FRAME_SIZE + REPLAY_TRAILER_SIZE);
    CHECK(a.state_hash != 0);

    // Тот же seed и те же тики дважды → одинаковый хэш (детерминизм конвейера).
    const RunResult a2 = record_run(1234, TICKS);
    CHECK(a2.state_hash == a.state_hash);
    CHECK(a2.timeline_hash == a.timeline_hash);

    // replay из памяти: бит-в-бит тот же хэш состояния.
    const u64 played = play_run(g_rec, a.bytes, TICKS, 1234);
    CHECK(played == a.state_hash);
    std::printf("  replay hash=%016llx state=%016llx\n",
                static_cast<unsigned long long>(a.timeline_hash),
                static_cast<unsigned long long>(a.state_hash));

    // Файловый roundtrip.
    const char* path = "test_replay.fsrp";
    CHECK(replay_save_file(path, g_rec, a.bytes));
    u32 loaded = 0;
    CHECK(replay_load_file(path, g_copy, sizeof(g_copy), loaded));
    CHECK(loaded == a.bytes);
    CHECK(std::memcmp(g_copy, g_rec, a.bytes) == 0);
    const u64 played_file = play_run(g_copy, loaded, TICKS, 1234);
    CHECK(played_file == a.state_hash);
    // Слишком маленький буфер чтения → корректный отказ.
    u32 small = 0;
    CHECK(!replay_load_file(path, g_copy, a.bytes - 1, small));
    CHECK(small == 0);
    std::remove(path);
    CHECK(!replay_load_file(path, g_copy, sizeof(g_copy), small));

    // Другой seed → другой таймлайн и другое состояние.
    const RunResult b = record_run(1235, TICKS);
    CHECK(b.state_hash != a.state_hash);
    CHECK(b.timeline_hash != a.timeline_hash);

    // Тот же seed, но другие входы → другое состояние.
    const RunResult c = record_run(1234, TICKS, 60);
    CHECK(c.state_hash != a.state_hash);
    CHECK(c.timeline_hash != a.timeline_hash);
}

static void test_hold_and_reset() {
    ReplayRecorder rec;
    CHECK(replay_record_begin(rec, g_rec, sizeof(g_rec), 7, 0));
    StickSample s0 = make_sample(7, 0);
    StickSample s5 = make_sample(7, 5);
    s5.ch[0] = 2000;
    CHECK(replay_record_sample(rec, 0, s0, false, false));
    CHECK(replay_record_sample(rec, 5, s5, true, true));
    CHECK(replay_record_end(rec));

    ReplayPlayer pl;
    CHECK(replay_play_begin(pl, g_rec, replay_record_bytes(rec)));
    StickSample s{};
    bool armed = false;
    bool reset = false;
    for (u32 t = 0; t <= 4; ++t) {
        replay_play_tick(pl, t, s, armed, reset);
        CHECK(!reset);
        CHECK(s.ch[0] == s0.ch[0]);   // держится последний семпл (s не пересоздаётся)
        CHECK(!armed);
    }
    replay_play_tick(pl, 5, s, armed, reset);
    CHECK(reset);
    CHECK(armed);
    CHECK(s.ch[0] == 2000);
    replay_play_tick(pl, 6, s, armed, reset);
    CHECK(!reset);                  // reset-бит не повторяется
    CHECK(armed);
    CHECK(s.ch[0] == 2000);
    CHECK(replay_play_done(pl));
}

static void test_empty_and_errors() {
    // Пустая запись (0 кадров) — валидный таймлайн.
    {
        ReplayRecorder rec;
        CHECK(replay_record_begin(rec, g_rec, sizeof(g_rec), 1, 0));
        CHECK(replay_record_end(rec));
        ReplayPlayer pl;
        CHECK(replay_play_begin(pl, g_rec, replay_record_bytes(rec)));
        CHECK(replay_play_frames(pl) == 0);
        CHECK(replay_play_done(pl));
        StickSample s{};
        bool armed = false, reset = false;
        CHECK(!replay_play_tick(pl, 0, s, armed, reset));
    }

    // Переполнение буфера: 2 кадра влезают, третий → failed, запись невалидна.
    {
        u8 tiny[REPLAY_HEADER_SIZE + 2 * REPLAY_FRAME_SIZE + REPLAY_TRAILER_SIZE];
        ReplayRecorder rec;
        CHECK(replay_record_begin(rec, tiny, sizeof(tiny), 1, 0));
        const StickSample s = make_sample(1, 0);
        CHECK(replay_record_sample(rec, 0, s, false, false));
        CHECK(replay_record_sample(rec, 1, s, false, false));
        CHECK(!replay_record_sample(rec, 2, s, false, false));
        CHECK(!replay_record_end(rec));
    }

    // Нарушение порядка тиков → failed.
    {
        ReplayRecorder rec;
        CHECK(replay_record_begin(rec, g_rec, sizeof(g_rec), 1, 0));
        const StickSample s = make_sample(1, 0);
        CHECK(replay_record_sample(rec, 10, s, false, false));
        CHECK(!replay_record_sample(rec, 9, s, false, false));
        CHECK(!replay_record_end(rec));
    }

    // Нулевой/недостаточный буфер записи.
    {
        ReplayRecorder rec;
        CHECK(!replay_record_begin(rec, nullptr, 0, 0, 0));
        u8 small[8];
        CHECK(!replay_record_begin(rec, small, sizeof(small), 0, 0));
    }
}

static void test_corruption() {
    const u32 TICKS = 200;
    const RunResult a = record_run(99, TICKS);
    CHECK(a.bytes > REPLAY_HEADER_SIZE + REPLAY_TRAILER_SIZE);

    ReplayPlayer pl;
    // Целая запись проходит.
    CHECK(replay_play_begin(pl, g_rec, a.bytes));

    // Порча в кадре → неверный trailer hash.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[REPLAY_HEADER_SIZE + REPLAY_FRAME_SIZE + 3] ^= 0xFF;
    CHECK(!replay_play_begin(pl, g_copy, a.bytes));

    // Порча header → неверный header hash.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[8] ^= 0xFF;                       // seed
    CHECK(!replay_play_begin(pl, g_copy, a.bytes));

    // Неверный magic.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[0] ^= 0xFF;
    CHECK(!replay_play_begin(pl, g_copy, a.bytes));

    // Неверная версия.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[4] = 0xFF;
    CHECK(!replay_play_begin(pl, g_copy, a.bytes));

    // Порча trailer.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[a.bytes - 1] ^= 0xFF;
    CHECK(!replay_play_begin(pl, g_copy, a.bytes));

    // Обрезка на 1 байт.
    CHECK(!replay_play_begin(pl, g_rec, a.bytes - 1));

    // Лишний байт: строгая проверка размера.
    std::memcpy(g_copy, g_rec, a.bytes);
    g_copy[a.bytes] = 0;
    CHECK(!replay_play_begin(pl, g_copy, a.bytes + 1));

    // Слишком короткий буфер / nullptr.
    CHECK(!replay_play_begin(pl, g_rec, REPLAY_HEADER_SIZE + REPLAY_TRAILER_SIZE - 1));
    CHECK(!replay_play_begin(pl, nullptr, a.bytes));

    // После всех отказов проигрыватель остаётся невалидным и не двигается.
    StickSample s{};
    bool armed = false, reset = false;
    CHECK(!replay_play_tick(pl, 0, s, armed, reset));
}

int main() {
    test_roundtrip();
    test_hold_and_reset();
    test_empty_and_errors();
    test_corruption();
    if (failures) {
        std::printf("test_replay: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_replay: PASS\n");
    return 0;
}
