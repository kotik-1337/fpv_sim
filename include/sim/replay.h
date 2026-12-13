#pragma once
#include "core/types.h"
#include "platform/hid.h"
#include "physics/physics.h"

namespace fs {

// TASK-15r: запись/воспроизведение входного таймлайна (seed + timeline).
// Хранилище без heap: вызывающий передаёт буфер фиксированного размера.
//
// Формат (little-endian):
//   header 32 B: magic 'F','S','R','P' u32 | version u16 | flags u16 |
//                seed u32 | frames u32 | first_tick u64 | FNV-1a64 header
//   frame  40 B: t_us u64 | ch[8] i16 | tick u32 | buttons u16 | seq u8 |
//                flags u8 (bit0 armed, bit1 reset) | reserved[8] = 0
//   trailer 16 B: end magic 'R','E','N','D' u32 | frames u32 |
//                 FNV-1a64 по header+кадрам
//
// Кадр фиксирует эффективный StickSample на тике (после poll) плюс armed/reset.
// Между кадрами вход удерживается последним значением. FCInput отдельно не
// пишется: gyro/vbat/rpm выводятся из детерминированного состояния, rc из стиков.

constexpr u32 REPLAY_VERSION     = 1;
constexpr u32 REPLAY_HEADER_SIZE = 32;
constexpr u32 REPLAY_FRAME_SIZE  = 40;
constexpr u32 REPLAY_TRAILER_SIZE = 16;
// 65536 кадров: ~65 с записи при опросе входа 1 кГц, ~2.5 МБ.
constexpr u32 REPLAY_MAX_FRAMES  = 1u << 16;
constexpr u32 REPLAY_BYTES_MAX   =
    REPLAY_HEADER_SIZE + REPLAY_MAX_FRAMES * REPLAY_FRAME_SIZE + REPLAY_TRAILER_SIZE;

constexpr u8 REPLAY_FLAG_ARMED = 1u << 0;
constexpr u8 REPLAY_FLAG_RESET = 1u << 1;   // phys_reset + fc_reset на этом тике

// ── запись ─────────────────────────────────────────────────────────────
struct ReplayRecorder {
    u8*  buf;          // внешний буфер
    u32  cap;          // ёмкость, байт
    u32  used;         // записано, байт (header + кадры [+ trailer])
    u32  frames;
    u32  seed;
    u64  first_tick;
    u32  last_tick;
    bool active;
    bool failed;       // переполнение/нарушение порядка тиков
    bool finalized;
};

bool replay_record_begin(ReplayRecorder& r, u8* buffer, u32 capacity,
                         u32 seed, u64 first_tick);
bool replay_record_sample(ReplayRecorder& r, u32 tick, const StickSample& s,
                          bool armed, bool reset);
bool replay_record_end(ReplayRecorder& r);        // финализирует header+trailer
u32  replay_record_bytes(const ReplayRecorder& r);
u32  replay_record_frames(const ReplayRecorder& r);
u64  replay_record_hash(const ReplayRecorder& r); // hash таймлайна (после end)

// ── воспроизведение ────────────────────────────────────────────────────
struct ReplayPlayer {
    const u8* data;
    u32  size;
    u32  frames;
    u32  seed;
    u64  first_tick;
    u32  cursor;
    u64  timeline_hash;
    bool valid;
};

// Валидирует magic/version/размер/header-hash/trailer-hash. Битый или
// обрезанный буфер → false, без выхода за границы.
bool replay_play_begin(ReplayPlayer& p, const u8* data, u32 size);
// Применяет все кадры с frame.tick <= tick. Возвращает true, если применился
// хотя бы один кадр. reset=true ровно один раз на кадр с битом RESET.
bool replay_play_tick(ReplayPlayer& p, u32 tick, StickSample& s,
                      bool& armed, bool& reset);
bool replay_play_done(const ReplayPlayer& p);
u32  replay_play_seed(const ReplayPlayer& p);
u32  replay_play_frames(const ReplayPlayer& p);
u64  replay_play_hash(const ReplayPlayer& p);

// ── файловый ввод/вывод (без heap под данные) ──────────────────────────
bool replay_save_file(const char* path, const u8* data, u32 size);
bool replay_load_file(const char* path, u8* buffer, u32 capacity, u32& size_out);

// ── детерминированный хэш состояния ───────────────────────────────────
// FNV-1a64; хэшируются биты f32 (memcpy), без padding'ов структур.
constexpr u64 REPLAY_HASH_BASIS = 14695981039346656037ull;

u64 replay_hash_bytes(u64 h, const void* data, u32 size);
u64 replay_hash_u32(u64 h, u32 v);
u64 replay_hash_f32(u64 h, f32 v);
u64 replay_hash_body(u64 h, const BodyState& s);
u64 replay_hash_fc(u64 h);              // fc_debug_terms + fc_get_rpm_estimate
u64 replay_hash_state(const BodyState& s);  // body + FC-состояние
u64 replay_state_hash();               // replay_hash_state(phys_state())

} // namespace fs
