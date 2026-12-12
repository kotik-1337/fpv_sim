#pragma once
#include "types.h"

namespace fs {

// ── 2.1 Время и интегратор ─────────────────────────────────────────────
constexpr f32 PHYS_DT      = 0.001f;
constexpr f32 FC_DT        = 0.001f;   // {FIX} FC 1 кГц синхронизирован с физикой (был 0.00025 при FC_RATIO=1)
constexpr u32 FC_RATIO     = 1;   // {FIX} FC синхронизирован с физикой 1 кГц:
                                  // при 4 подшагах с одним и тем же gyro D/FF давали 4× скачки
constexpr u32 MAX_CATCHUP_STEPS = 100;
constexpr f32 MAX_FRAME_DELTA_S = 0.1f;
constexpr f32 G            = 9.80665f;
constexpr f32 AIR_RHO      = 1.225f;

// ── 2.2 Дрон 5" race 4S (PHASE 0) ──────────────────────────────────────
constexpr f32 MASS_KG      = 0.600f;
constexpr Vec3 INERTIA     = {0.0021f, 0.0024f, 0.0040f};
constexpr f32 ARM_LENGTH   = 0.115f;
constexpr f32 PROP_R       = 0.063f;
constexpr u32 PROP_BLADES  = 3;
constexpr f32 KT           = 1.36e-6f;
constexpr f32 KQ_RATIO     = 0.070f;
constexpr f32 MOTOR_TAU    = 0.012f;
constexpr f32 OMEGA_MAX    = 2600.0f;
constexpr f32 KV           = 2300.0f;
constexpr f32 HOVER_THROTTLE_REF = 0.40f;
constexpr f32 BODY_DRAG_CDA = 0.035f;
constexpr f32 ANG_DRAG     = 0.0040f;
constexpr f32 YAW_TORQUE_GAIN = 3.0f;  // {ADDENDUM} усиление реактивного момента винтов (TASK-14a)

// Betaflight 4.5 PID/рейты (ADDENDUM, ресерч 2026-12-12)
constexpr f32 BF_PTERM_SCALE = 0.032029f;
constexpr f32 BF_ITERM_SCALE = 0.244381f;
constexpr f32 BF_DTERM_SCALE = 0.000529f;
constexpr f32 BF_FF_SCALE   = 0.013754f;
constexpr f32 BF_PIDSUM_LIMIT = 500.0f;
constexpr f32 BF_MIXER_SCALING = 1000.0f;
constexpr f32 BF_CENTER_RATE_DPS = 70.0f;   // rcRates=7 → 70°/с в центре (ACTUAL)
constexpr f32 BF_MAX_RATE_DPS = 670.0f;     // rates=67 → 670°/с на полном стике
constexpr f32 IDLE_TARGET_RPM = 1500.0f;    // dynamic idle
constexpr u32 NOTCH_HARMONIC = 3;           // 3-я гармоника blade-pass
constexpr f32 NOTCH_MIN_HZ = 80.0f;
constexpr f32 NOTCH_MAX_HZ = 400.0f;   // {FIX} при 1 кГц: выше 0.4·fs alpha<0 → коэффициенты взрываются
constexpr f32 MOTOR_SLEW = 0.02f;      // {ADDENDUM}	max изменение DShot-команды за 1 мс (полный ход ~50 мс)

// ── 2.3 Батарея 4S 1300 mAh ────────────────────────────────────────────
constexpr u32 BATT_CELLS   = 4;
constexpr f32 BATT_CAP_AH  = 1.3f;
constexpr f32 BATT_R0      = 0.030f;
constexpr f32 BATT_R1      = 0.030f;
constexpr f32 BATT_C1      = 1.0f;
constexpr f32 BATT_CUTOFF_V = 3.30f;
constexpr f32 ESC_EFF      = 0.92f;
constexpr f32 BATT_OCV[10] = {4.20f, 4.10f, 4.02f, 3.94f, 3.86f,
                              3.78f, 3.68f, 3.56f, 3.42f, 3.30f};

// ── 2.4 Аэродинамика ───────────────────────────────────────────────────
constexpr u32 CT_TABLE_N   = 32;
constexpr f32 J_MIN        = 0.0f;
constexpr f32 J_MAX        = 0.8f;
constexpr f32 CT_AT_J0     = 1.0f;
constexpr f32 CT_AT_J08    = 0.35f;
constexpr f32 VRS_K        = 0.35f;
constexpr f32 PROPWAKE_DECAY = 2.0f;
constexpr f32 PROPWAKE_RADIAL = 1.3f;
constexpr u32 BODY_PANELS  = 6;

// ── 2.5 Коллизии ───────────────────────────────────────────────────────
constexpr f32 CELL_SIZE    = 2.0f;
constexpr u32 HASH_BUCKETS = 4096;
constexpr f32 DRONE_SPHERE_R = 0.030f;
constexpr f32 ARM_SPHERE_R = 0.022f;
constexpr u32 SPHERE_COUNT = 6;
constexpr f32 RESTITUTION  = 0.25f;
constexpr f32 FRICTION_MU  = 0.40f;
constexpr u32 MAX_CONTACTS = 16;

// ── 2.6 Трасса и процедурка ────────────────────────────────────────────
constexpr u32 DEFAULT_SEED = 0xC0FFEEu;
constexpr f32 GATE_SPACING_MIN = 8.0f;
constexpr f32 GATE_SPACING_MAX = 20.0f;
constexpr f32 GATE_TURN_MAX_DEG = 70.0f;
constexpr f32 GATE_H_MIN = 1.0f;
constexpr f32 GATE_H_MAX = 6.0f;
constexpr u32 GATE_COUNT = 100;
constexpr u32 OBSTACLE_COUNT = 400;
constexpr f32 OBSTACLE_MIN_DIST = 2.5f;
constexpr u32 TEX_ATLAS_SIZE = 1024;
constexpr u32 TEX_TILE_SIZE = 256;
constexpr u32 TEX_PADDING = 4;
constexpr u32 NOISE_OCTAVES = 4;
constexpr u32 MAX_VERTS = 200000;

// ── 2.7 Рендер и звук ──────────────────────────────────────────────────
constexpr f32 TARGET_FRAME_MS = 14.0f;
constexpr f32 RENDER_SCALE_MIN = 0.70f;
constexpr f32 RENDER_SCALE_STEP = 0.05f;
constexpr u32 MAX_DRAW_CALLS = 40;
constexpr f32 MB_KEEP = 0.35f;
constexpr u32 MB_TAPS = 8;
constexpr f32 MB_START_SPEED = 12.0f;
constexpr f32 SHADOW_FADE_H = 4.0f;
constexpr u32 WAVETABLE_SAMPLES = 256;
constexpr u32 WAVETABLE_MIPS = 4;
constexpr u32 HARMONICS = 8;
constexpr u32 AUDIO_RATE = 44100;
constexpr u32 MAX_AUDIO_VOICES = 4;

// ── 2.8 Ввод ───────────────────────────────────────────────────────────
constexpr u32 HID_VID = 0x1209;
constexpr u32 HID_PID = 0x4F54;
constexpr u32 HID_REPORT_SIZE = 64;
constexpr u32 HID_QUEUES = 8;
constexpr i16 RC_MIN = 1000, RC_MID = 1500, RC_MAX = 2000;
constexpr f32 INPUT_LATENCY_BUDGET_MS = 3.0f;
constexpr u32 GAMEPAD_POLL_HZ = 250;

} // namespace fs
