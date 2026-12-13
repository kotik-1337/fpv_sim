#include "sim/replay.h"
#include "fc/fc_api.h"
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Смещения формата (см. include/sim/replay.h).
constexpr u32 HDR_MAGIC = 0, HDR_VERSION = 4, HDR_SEED = 8,
              HDR_FRAMES = 12, HDR_FIRST_TICK = 16, HDR_HASH = 24;
constexpr u32 FRM_T_US = 0, FRM_CH = 8, FRM_TICK = 24, FRM_BUTTONS = 28,
              FRM_SEQ = 30, FRM_FLAGS = 31, FRM_RESERVED = 32;
constexpr u32 TRL_MAGIC = 0, TRL_FRAMES = 4, TRL_HASH = 8;
constexpr u32 REPLAY_MAGIC = 0x50525346u;      // 'F','S','R','P' LE
constexpr u32 REPLAY_END_MAGIC = 0x444E4552u;  // 'R','E','N','D' LE

void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v);
    p[1] = static_cast<u8>(v >> 8);
}
u16 get_u16(const u8* p) {
    return static_cast<u16>(static_cast<u16>(p[0]) | (static_cast<u16>(p[1]) << 8));
}
void put_u32(u8* p, u32 v) {
    for (u32 i = 0; i < 4; ++i) p[i] = static_cast<u8>(v >> (8 * i));
}
u32 get_u32(const u8* p) {
    u32 v = 0;
    for (u32 i = 0; i < 4; ++i) v |= static_cast<u32>(p[i]) << (8 * i);
    return v;
}
void put_u64(u8* p, u64 v) {
    for (u32 i = 0; i < 8; ++i) p[i] = static_cast<u8>(v >> (8 * i));
}
u64 get_u64(const u8* p) {
    u64 v = 0;
    for (u32 i = 0; i < 8; ++i) v |= static_cast<u64>(p[i]) << (8 * i);
    return v;
}

u64 hash_header(const u8* data) {
    return replay_hash_bytes(REPLAY_HASH_BASIS, data, HDR_HASH);
}

} // namespace

// ── хэширование ───────────────────────────────────────────────────────
u64 replay_hash_bytes(u64 h, const void* data, u32 size) {
    if (!data || size == 0) return h;
    const u8* p = static_cast<const u8*>(data);
    for (u32 i = 0; i < size; ++i) {
        h ^= static_cast<u64>(p[i]);
        h *= 1099511628211ull;
    }
    return h;
}

u64 replay_hash_u32(u64 h, u32 v) {
    h ^= static_cast<u64>(v);
    h *= 1099511628211ull;
    return h;
}

u64 replay_hash_f32(u64 h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return replay_hash_u32(h, bits);
}

u64 replay_hash_body(u64 h, const BodyState& s) {
    h = replay_hash_f32(h, s.p.x);
    h = replay_hash_f32(h, s.p.y);
    h = replay_hash_f32(h, s.p.z);
    h = replay_hash_f32(h, s.q.w);
    h = replay_hash_f32(h, s.q.x);
    h = replay_hash_f32(h, s.q.y);
    h = replay_hash_f32(h, s.q.z);
    h = replay_hash_f32(h, s.v.x);
    h = replay_hash_f32(h, s.v.y);
    h = replay_hash_f32(h, s.v.z);
    h = replay_hash_f32(h, s.w.x);
    h = replay_hash_f32(h, s.w.y);
    h = replay_hash_f32(h, s.w.z);
    for (u32 m = 0; m < 4; ++m) {
        h = replay_hash_f32(h, s.motor[m].omega);
        h = replay_hash_f32(h, s.motor[m].cmd);
        h = replay_hash_f32(h, s.motor[m].current);
    }
    h = replay_hash_f32(h, s.soc);
    h = replay_hash_f32(h, s.vbat);
    h = replay_hash_f32(h, s.vpol);
    h = replay_hash_u32(h, static_cast<u32>(s.tick));
    h = replay_hash_u32(h, static_cast<u32>(s.tick >> 32));
    return h;
}

u64 replay_hash_fc(u64 h) {
    float p[3], i[3], d[3], f[3];
    fc_debug_terms(p, i, d, f);
    for (u32 k = 0; k < 3; ++k) {
        h = replay_hash_f32(h, p[k]);
        h = replay_hash_f32(h, i[k]);
        h = replay_hash_f32(h, d[k]);
        h = replay_hash_f32(h, f[k]);
    }
    for (u32 m = 0; m < 4; ++m)
        h = replay_hash_f32(h, fc_get_rpm_estimate(static_cast<uint8_t>(m)));
    return h;
}

u64 replay_hash_state(const BodyState& s) {
    u64 h = replay_hash_body(REPLAY_HASH_BASIS, s);
    return replay_hash_fc(h);
}

u64 replay_state_hash() {
    return replay_hash_state(phys_state());
}

// ── запись ────────────────────────────────────────────────────────────
bool replay_record_begin(ReplayRecorder& r, u8* buffer, u32 capacity,
                         u32 seed, u64 first_tick) {
    r = ReplayRecorder{};
    if (!buffer || capacity < REPLAY_HEADER_SIZE + REPLAY_TRAILER_SIZE) return false;
    r.buf = buffer;
    r.cap = capacity;
    r.used = REPLAY_HEADER_SIZE;
    r.seed = seed;
    r.first_tick = first_tick;
    r.last_tick = static_cast<u32>(first_tick);
    r.active = true;

    std::memset(buffer, 0, REPLAY_HEADER_SIZE);
    put_u32(buffer + HDR_MAGIC, REPLAY_MAGIC);
    put_u16(buffer + HDR_VERSION, static_cast<u16>(REPLAY_VERSION));
    put_u32(buffer + HDR_SEED, seed);
    put_u64(buffer + HDR_FIRST_TICK, first_tick);
    put_u64(buffer + HDR_HASH, hash_header(buffer));
    return true;
}

bool replay_record_sample(ReplayRecorder& r, u32 tick, const StickSample& s,
                          bool armed, bool reset) {
    if (!r.active || r.failed) return false;
    if (r.frames > 0 && tick < r.last_tick) {   // таймлайн должен быть неубывающим
        r.failed = true;
        return false;
    }
    if (static_cast<u64>(r.used) + REPLAY_FRAME_SIZE + REPLAY_TRAILER_SIZE > r.cap) {
        r.failed = true;
        return false;
    }
    u8* f = r.buf + r.used;
    put_u64(f + FRM_T_US, s.t_us);
    for (u32 i = 0; i < 8; ++i)
        put_u16(f + FRM_CH + i * 2, static_cast<u16>(s.ch[i]));
    put_u32(f + FRM_TICK, tick);
    put_u16(f + FRM_BUTTONS, s.buttons);
    f[FRM_SEQ] = s.seq;
    f[FRM_FLAGS] = static_cast<u8>((armed ? REPLAY_FLAG_ARMED : 0u) |
                                  (reset ? REPLAY_FLAG_RESET : 0u));
    for (u32 i = 0; i < 8; ++i) f[FRM_RESERVED + i] = 0;

    r.used += REPLAY_FRAME_SIZE;
    ++r.frames;
    r.last_tick = tick;
    return true;
}

bool replay_record_end(ReplayRecorder& r) {
    if (!r.active) return false;
    r.active = false;
    if (r.failed) return false;

    put_u32(r.buf + HDR_FRAMES, r.frames);
    put_u64(r.buf + HDR_HASH, hash_header(r.buf));

    u8* t = r.buf + r.used;
    put_u32(t + TRL_MAGIC, REPLAY_END_MAGIC);
    put_u32(t + TRL_FRAMES, r.frames);
    put_u64(t + TRL_HASH, replay_hash_bytes(REPLAY_HASH_BASIS, r.buf, r.used));
    r.used += REPLAY_TRAILER_SIZE;
    r.finalized = true;
    return true;
}

u32 replay_record_bytes(const ReplayRecorder& r) { return r.used; }
u32 replay_record_frames(const ReplayRecorder& r) { return r.frames; }

u64 replay_record_hash(const ReplayRecorder& r) {
    if (!r.finalized || r.used < REPLAY_TRAILER_SIZE) return 0;
    return get_u64(r.buf + r.used - REPLAY_TRAILER_SIZE + TRL_HASH);
}

// ── воспроизведение ───────────────────────────────────────────────────
bool replay_play_begin(ReplayPlayer& p, const u8* data, u32 size) {
    p = ReplayPlayer{};
    if (!data || size < REPLAY_HEADER_SIZE + REPLAY_TRAILER_SIZE) return false;
    if (get_u32(data + HDR_MAGIC) != REPLAY_MAGIC) return false;
    if (get_u16(data + HDR_VERSION) != REPLAY_VERSION) return false;
    if (get_u64(data + HDR_HASH) != hash_header(data)) return false;

    const u32 frames = get_u32(data + HDR_FRAMES);
    const u64 expect = static_cast<u64>(REPLAY_HEADER_SIZE) +
                       static_cast<u64>(frames) * REPLAY_FRAME_SIZE + REPLAY_TRAILER_SIZE;
    if (expect != static_cast<u64>(size)) return false;

    const u8* t = data + size - REPLAY_TRAILER_SIZE;
    if (get_u32(t + TRL_MAGIC) != REPLAY_END_MAGIC) return false;
    if (get_u32(t + TRL_FRAMES) != frames) return false;
    const u64 payload_hash = replay_hash_bytes(REPLAY_HASH_BASIS, data,
                                               size - REPLAY_TRAILER_SIZE);
    if (get_u64(t + TRL_HASH) != payload_hash) return false;

    p.data = data;
    p.size = size;
    p.frames = frames;
    p.seed = get_u32(data + HDR_SEED);
    p.first_tick = get_u64(data + HDR_FIRST_TICK);
    p.timeline_hash = payload_hash;
    p.valid = true;
    return true;
}

bool replay_play_tick(ReplayPlayer& p, u32 tick, StickSample& s,
                      bool& armed, bool& reset) {
    reset = false;
    if (!p.valid) return false;
    bool applied = false;
    while (p.cursor < p.frames) {
        const u8* f = p.data + REPLAY_HEADER_SIZE + p.cursor * REPLAY_FRAME_SIZE;
        if (get_u32(f + FRM_TICK) > tick) break;
        s.t_us = get_u64(f + FRM_T_US);
        for (u32 i = 0; i < 8; ++i)
            s.ch[i] = static_cast<i16>(get_u16(f + FRM_CH + i * 2));
        s.buttons = get_u16(f + FRM_BUTTONS);
        s.seq = f[FRM_SEQ];
        const u8 flags = f[FRM_FLAGS];
        armed = (flags & REPLAY_FLAG_ARMED) != 0;
        if (flags & REPLAY_FLAG_RESET) reset = true;
        ++p.cursor;
        applied = true;
    }
    return applied;
}

bool replay_play_done(const ReplayPlayer& p) { return p.cursor >= p.frames; }
u32 replay_play_seed(const ReplayPlayer& p) { return p.seed; }
u32 replay_play_frames(const ReplayPlayer& p) { return p.frames; }
u64 replay_play_hash(const ReplayPlayer& p) { return p.timeline_hash; }

// ── файлы ────────────────────────────────────────────────────────────
bool replay_save_file(const char* path, const u8* data, u32 size) {
    if (!path || !data || size == 0) return false;
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const size_t n = std::fwrite(data, 1, size, f);
    const int rc = std::fclose(f);
    return n == size && rc == 0;
}

bool replay_load_file(const char* path, u8* buffer, u32 capacity, u32& size_out) {
    size_out = 0;
    if (!path || !buffer) return false;
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) { std::fclose(f); return false; }
    const long sz = std::ftell(f);
    if (sz <= 0 || static_cast<u64>(sz) > capacity) { std::fclose(f); return false; }
    if (std::fseek(f, 0, SEEK_SET) != 0) { std::fclose(f); return false; }
    const size_t n = std::fread(buffer, 1, static_cast<size_t>(sz), f);
    std::fclose(f);
    if (n != static_cast<size_t>(sz)) return false;
    size_out = static_cast<u32>(sz);
    return true;
}

} // namespace fs
