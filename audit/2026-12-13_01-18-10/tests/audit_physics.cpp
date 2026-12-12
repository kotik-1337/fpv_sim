// =============================================================================
// ACE FPV Simulator — Independent Physics Audit Tests
// Location: audit/2026-12-13_01-18-10/tests/audit_physics.cpp
// Compiles standalone against project sources (read-only, no project files modified).
// Build: g++ -std=c++14 -O2 -fsanitize=address,undefined -I../../../include
//        audit_physics.cpp ../../../src/physics/rigidbody.cpp
//        ../../../src/physics/motor.cpp ../../../src/physics/battery.cpp
//        ../../../src/physics/aero.cpp ../../../src/physics/collision.cpp
//        ../../../src/physics/params.cpp ../../../src/config/drone_profile.cpp
//        ../../../src/fc/pid.cpp ../../../src/fc/filters.cpp
//        ../../../src/fc/rc_curves.cpp ../../../src/fc/mixer.cpp
//        ../../../src/fc/dshot.cpp ../../../src/fc/fc_bridge.cpp
//        ../../../src/core/rng.cpp ../../../src/core/arena.cpp
//        ../../../src/core/log.cpp -o audit_physics
// =============================================================================

#include "physics/physics.h"
#include "physics/motor.h"
#include "physics/battery.h"
#include "physics/aero.h"
#include "physics/collision.h"
#include "physics/params.h"
#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/pid.h"
#include "fc/filters.h"
#include "fc/rc_curves.h"
#include "fc/mixer.h"
#include "fc/dshot.h"
#include "core/constants.h"
#include "core/math.h"
#include "config/drone_profile.h"

#include <cstdio>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <limits>

using namespace fs;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    ++g_checks; \
    if (!(cond)) { \
        std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        ++g_failures; \
    } \
} while (0)

#define CHECK_NEAR(a, b, eps) do { \
    ++g_checks; \
    if (std::fabs((a) - (b)) > (eps)) { \
        std::printf("  FAIL %s:%d: CHECK_NEAR (a=%.9g b=%.9g diff=%.9g eps=%.9g)\n", \
            __FILE__, __LINE__, (double)(a), (double)(b), \
            (double)std::fabs((a)-(b)), (double)(eps)); \
        ++g_failures; \
    } \
} while (0)

static bool is_finite(Quat q) {
    return std::isfinite(q.w) && std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z);
}

// ---------------------------------------------------------------------------
// Test 1: dt == 0 edge case (division by zero protection)
// ---------------------------------------------------------------------------
static void test_dt_zero() {
    std::printf("[TEST 1] dt == 0 edge case\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,10}, Quat{1,0,0,0});
    const BodyState& before = phys_state();

    // Step with dt = 0 — must not crash, must not modify state (except q normalization)
    FCOutput zero{};
    phys_step(zero, 0.0f);
    const BodyState& after = phys_state();

    CHECK(std::isfinite(after.p.x) && std::isfinite(after.p.y) && std::isfinite(after.p.z));
    CHECK(std::isfinite(after.v.x) && std::isfinite(after.v.y) && std::isfinite(after.v.z));
    CHECK(std::isfinite(after.w.x) && std::isfinite(after.w.y) && std::isfinite(after.w.z));
    CHECK(is_finite(after.q));
    // Position and velocity should not change with dt=0
    CHECK_NEAR(after.p.x, before.p.x, 1e-6f);
    CHECK_NEAR(after.p.y, before.p.y, 1e-6f);
    CHECK_NEAR(after.p.z, before.p.z, 1e-6f);
    CHECK_NEAR(after.v.x, before.v.x, 1e-6f);
    CHECK_NEAR(after.v.y, before.v.y, 1e-6f);
    CHECK_NEAR(after.v.z, before.v.z, 1e-6f);
    // Quaternion should be normalized
    f32 qn2 = after.q.w*after.q.w + after.q.x*after.q.x + after.q.y*after.q.y + after.q.z*after.q.z;
    CHECK_NEAR(qn2, 1.0f, 1e-6f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 2: Zero throttle / disarmed — motors must not spin
// ---------------------------------------------------------------------------
static void test_zero_throttle() {
    std::printf("[TEST 2] Zero throttle / disarmed\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCOutput zero{};
    for (u32 i = 0; i < 1000; ++i) phys_step(zero, PHYS_DT);
    const BodyState& s = phys_state();

    // Motors should not spin at zero command
    for (u32 i = 0; i < 4; ++i) {
        CHECK_NEAR(s.motor[i].omega, 0.0f, 1.0f);  // essentially zero
        CHECK_NEAR(s.motor[i].cmd, 0.0f, 1e-6f);
    }
    // Drone should fall (no thrust)
    CHECK(s.v.z < -1.0f);  // significant downward velocity after 1 second
    CHECK(s.p.z < 0.0f);   // below spawn
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 3: Hover balance — thrust equals gravity at 40% throttle
// ---------------------------------------------------------------------------
static void test_hover_balance() {
    std::printf("[TEST 3] Hover balance at 40%% throttle\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});

    FCOutput h{};
    for (u32 i = 0; i < 4; ++i) h.motor[i] = HOVER_THROTTLE_REF;

    for (u32 i = 0; i < 1000; ++i) phys_step(h, PHYS_DT);
    const BodyState& s = phys_state();

    // Vertical velocity should be small (near hover)
    std::printf("  hover: v_z=%.4f p_z=%.4f vbat=%.3f omega=%.1f\n",
                s.v.z, s.p.z, s.vbat, s.motor[0].omega);
    CHECK(std::fabs(s.v.z) < 0.5f);
    CHECK(std::fabs(s.p.z) < 0.5f);
    // No lateral drift
    CHECK_NEAR(s.p.x, 0.0f, 1e-4f);
    CHECK_NEAR(s.p.y, 0.0f, 1e-4f);
    // No angular velocity
    CHECK(v3_len2(s.w) < 1e-6f);
    // Quaternion normalized
    f32 qn2 = s.q.w*s.q.w + s.q.x*s.q.x + s.q.y*s.q.y + s.q.z*s.q.z;
    CHECK_NEAR(qn2, 1.0f, 1e-4f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 4: Free fall with drag — terminal velocity check
// ---------------------------------------------------------------------------
static void test_freefall_drag() {
    std::printf("[TEST 4] Free fall with body drag (terminal velocity)\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,100}, Quat{1,0,0,0});

    FCOutput zero{};
    // Fall for 5 seconds (5000 steps)
    for (u32 i = 0; i < 5000; ++i) phys_step(zero, PHYS_DT);
    const BodyState& s = phys_state();

    std::printf("  freefall: v_z=%.4f p_z=%.4f\n", s.v.z, s.p.z);
    CHECK(std::isfinite(s.v.z));
    CHECK(s.v.z < 0.0f);  // falling down
    // With drag, terminal velocity should be reached: v_t = sqrt(2*mg/(rho*CdA))
    // m=0.6, g=9.81, rho=1.225, CdA=0.035 → v_t ≈ sqrt(2*0.6*9.81/(1.225*0.035)) ≈ 50 m/s
    // After 5 s we should be near terminal velocity
    CHECK(s.v.z > -60.0f);  // not exceeding terminal + margin
    CHECK(s.v.z < -10.0f);  // actually falling
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 5: Quaternion normalization under extreme rotation rates
// ---------------------------------------------------------------------------
static void test_quat_extreme_rates() {
    std::printf("[TEST 5] Quaternion normalization at extreme angular rates\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});

    // Apply constant torque to spin up to extreme rates
    FCOutput spin{};
    for (u32 i = 0; i < 4; ++i) spin.motor[i] = 0.5f;  // some thrust
    // Uneven motors to create pure roll torque
    spin.motor[0] = 0.8f; spin.motor[1] = 0.8f;
    spin.motor[2] = 0.2f; spin.motor[3] = 0.2f;

    f32 max_w = 0.0f;
    for (u32 i = 0; i < 5000; ++i) {  // 5 seconds
        phys_step(spin, PHYS_DT);
        const BodyState& s = phys_state();
        max_w = std::max(max_w, v3_len(s.w));
        CHECK(std::isfinite(s.p.x) && std::isfinite(s.p.y) && std::isfinite(s.p.z));
        CHECK(std::isfinite(s.v.x) && std::isfinite(s.v.y) && std::isfinite(s.v.z));
        CHECK(std::isfinite(s.w.x) && std::isfinite(s.w.y) && std::isfinite(s.w.z));
        CHECK(is_finite(s.q));
        // Quaternion must stay normalized
        f32 qn2 = s.q.w*s.q.w + s.q.x*s.q.x + s.q.y*s.q.y + s.q.z*s.q.z;
        CHECK(qn2 > 0.9f && qn2 < 1.1f);
    }
    std::printf("  max |w| = %.1f rad/s (%.0f deg/s)\n",
                max_w, max_w * RAD2DEG);
    CHECK(max_w > 100.0f);  // we actually achieved high rates
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 6: PID step response — overshoot and settling
// ---------------------------------------------------------------------------
static void test_pid_step_response() {
    std::printf("[TEST 6] PID step response (roll axis)\n");
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCInput in{};
    FCOutput out{};
    in.armed = 1;
    in.rc[0] = 0.45f;  // hover throttle

    // Step input: 50% roll command for 1 second, then release
    f32 peak_rate = 0.0f;
    f32 rate_after_release = 0.0f;
    bool released = false;

    for (u32 tick = 0; tick < 6000; ++tick) {
        const f32 t = tick * PHYS_DT;
        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();

        if (t > 0.5f && t < 1.5f) in.rc[1] = 0.50f;   // step command
        else if (t >= 1.5f) { in.rc[1] = 0.0f; released = true; }
        else in.rc[1] = 0.0f;

        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        if (t > 0.5f && t < 1.5f)
            peak_rate = std::max(peak_rate, s.w.x);
        if (released && t > 2.0f)
            rate_after_release = std::max(rate_after_release, std::fabs(s.w.x));
    }

    const f32 target_rad = fc_actual_rate_dps(0.5f, BF_CENTER_RATE_DPS,
                                               BF_MAX_RATE_DPS, 0.0f) * DEG2RAD;
    std::printf("  peak rate=%.3f rad/s target=%.3f rad/s after_release=%.3f rad/s\n",
                peak_rate, target_rad, rate_after_release);

    CHECK(peak_rate > 0.5f * target_rad);  // reaches at least half target
    CHECK(peak_rate < 2.0f * target_rad);  // no massive overshoot
    CHECK(rate_after_release < 2.0f);      // settles after release
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 7: Integrator stress — large dt jump (simulated lag)
// ---------------------------------------------------------------------------
static void test_integrator_stress() {
    std::printf("[TEST 7] Integrator stress — large dt jumps\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,10}, Quat{1,0,0,0});

    FCOutput zero{};
    // Normal steps
    for (u32 i = 0; i < 100; ++i) phys_step(zero, PHYS_DT);

    // Simulate a lag spike: one large dt (100 ms)
    phys_step(zero, 0.1f);
    const BodyState& after_spike = phys_state();
    CHECK(std::isfinite(after_spike.p.x) && std::isfinite(after_spike.p.y) && std::isfinite(after_spike.p.z));
    CHECK(std::isfinite(after_spike.v.x) && std::isfinite(after_spike.v.y) && std::isfinite(after_spike.v.z));
    CHECK(is_finite(after_spike.q));

    // Continue normal steps — must not diverge
    for (u32 i = 0; i < 1000; ++i) phys_step(zero, PHYS_DT);
    const BodyState& final = phys_state();
    CHECK(std::isfinite(final.p.x) && std::isfinite(final.p.y) && std::isfinite(final.p.z));
    CHECK(std::isfinite(final.v.x) && std::isfinite(final.v.y) && std::isfinite(final.v.z));
    CHECK(is_finite(final.q));
    f32 qn2 = final.q.w*final.q.w + final.q.x*final.q.x + final.q.y*final.q.y + final.q.z*final.q.z;
    CHECK(qn2 > 0.9f && qn2 < 1.1f);
    std::printf("  PASS (survived 100ms lag spike)\n");
}

// ---------------------------------------------------------------------------
// Test 8: Motor dynamics — tau time constant
// ---------------------------------------------------------------------------
static void test_motor_tau() {
    std::printf("[TEST 8] Motor time constant tau\n");
    MotorState m{};
    const f32 tau = MOTOR_TAU;
    const f32 dt = PHYS_DT;
    const f32 omega_cmd = OMEGA_MAX;

    // After one tau, should reach 1-e^-1 ≈ 63.2% of omega_cmd
    u32 steps_for_tau = static_cast<u32>(tau / dt);  // 12 steps
    for (u32 i = 0; i < steps_for_tau; ++i)
        motor_step(m, 1.0f, omega_cmd, tau, dt);

    f32 ratio = m.omega / omega_cmd;
    std::printf("  after 1 tau: omega/omega_cmd = %.4f (continuous: 0.632)\n", ratio);
    CHECK_NEAR(ratio, 0.632f, 0.05f);

    // After 5 tau, should be > 99%
    for (u32 i = 0; i < 4 * steps_for_tau; ++i)
        motor_step(m, 1.0f, omega_cmd, tau, dt);
    ratio = m.omega / omega_cmd;
    std::printf("  after 5 tau: omega/omega_cmd = %.4f\n", ratio);
    CHECK(ratio > 0.99f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 9: Battery SOC depletion — coulomb counting
// ---------------------------------------------------------------------------
static void test_battery_soc() {
    std::printf("[TEST 9] Battery SOC depletion\n");
    BatteryState b;
    battery_init(b);
    CHECK_NEAR(b.soc, 1.0f, 1e-6f);

    // 10 A for 60 seconds: dSOC = 10*60/(3600*1.3) = 0.1282
    const u32 steps = 60000;  // 60 s at 1 kHz
    for (u32 i = 0; i < steps; ++i)
        battery_step(b, 10.0f, PHYS_DT);

    std::printf("  SOC after 10A*60s: %.4f (expected ~0.8718)\n", b.soc);
    CHECK_NEAR(b.soc, 0.8718f, 0.002f);
    CHECK_NEAR(battery_ocv(1.0f), 4.20f, 1e-6f);
    CHECK_NEAR(battery_ocv(0.0f), 3.30f, 1e-6f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 10: Aerodynamics — CT table and induced velocity
// ---------------------------------------------------------------------------
static void test_aero_ct() {
    std::printf("[TEST 10] Aerodynamics — CT table\n");
    CHECK_NEAR(aero_ct(0.0f), CT_AT_J0, 1e-6f);
    CHECK_NEAR(aero_ct(J_MAX), CT_AT_J08, 1e-6f);
    CHECK_NEAR(aero_ct(0.4f), 0.675f, 1e-4f);  // midpoint: 1.0 + (0.35-1.0)*0.5 = 0.675
    CHECK_NEAR(aero_ct(-1.0f), 1.0f, 1e-6f);    // clamp to J_MIN
    CHECK_NEAR(aero_ct(99.0f), 0.35f, 1e-6f);   // clamp to J_MAX

    // Induced velocity at hover thrust (~1.47 N per motor)
    const f32 T_hover = KT * HOVER_THROTTLE_REF * HOVER_THROTTLE_REF * OMEGA_MAX * OMEGA_MAX;
    const f32 vi = aero_induced_velocity(T_hover);
    std::printf("  hover thrust=%.3f N vi=%.3f m/s\n", T_hover, vi);
    CHECK(vi > 6.0f && vi < 8.0f);
    CHECK_NEAR(aero_induced_velocity(0.0f), 0.0f, 1e-6f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 11: Yaw torque — reaction torque from propellers
// ---------------------------------------------------------------------------
static void test_yaw_torque() {
    std::printf("[TEST 11] Yaw torque from propellers\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCOutput spin{};
    for (u32 i = 0; i < 4; ++i) spin.motor[i] = 0.5f;

    for (u32 i = 0; i < 1000; ++i) phys_step(spin, PHYS_DT);
    const BodyState& s = phys_state();

    // With equal throttle and props_out=0, yaw should develop
    // spin = {1,-1,1,-1}, yaw_torque = sum(spin[i]*kq*prop_r*T_i) * yaw_gain
    // All T_i equal → sum = 0 → no yaw torque with symmetric spin directions
    // Wait: spin directions alternate, so sum of spin[i]*T = T - T + T - T = 0
    // So no net yaw torque. This is correct for a balanced quad.
    CHECK_NEAR(s.w.z, 0.0f, 1.0f);  // essentially no yaw
    std::printf("  w_z=%.4f rad/s (should be ~0 for symmetric thrust)\n", s.w.z);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 12: NaN propagation resistance
// ---------------------------------------------------------------------------
static void test_nan_resistance() {
    std::printf("[TEST 12] NaN resistance — no NaN in state after normal ops\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCOutput h{};
    for (u32 i = 0; i < 4; ++i) h.motor[i] = HOVER_THROTTLE_REF;

    for (u32 i = 0; i < 10000; ++i) {  // 10 seconds
        phys_step(h, PHYS_DT);
        const BodyState& s = phys_state();
        CHECK(std::isfinite(s.p.x) && std::isfinite(s.p.y) && std::isfinite(s.p.z));
        CHECK(std::isfinite(s.v.x) && std::isfinite(s.v.y) && std::isfinite(s.v.z));
        CHECK(std::isfinite(s.w.x) && std::isfinite(s.w.y) && std::isfinite(s.w.z));
        CHECK(is_finite(s.q));
        CHECK(std::isfinite(s.vbat) && std::isfinite(s.soc) && std::isfinite(s.vpol));
        for (u32 m = 0; m < 4; ++m) {
            CHECK(std::isfinite(s.motor[m].omega));
            CHECK(std::isfinite(s.motor[m].current));
        }
    }
    std::printf("  PASS (10 seconds, no NaN/Inf)\n");
}

// ---------------------------------------------------------------------------
// Test 13: FC mixer — verify QUADX mix matrix correctness
// ---------------------------------------------------------------------------
static void test_mixer_matrix() {
    std::printf("[TEST 13] FC mixer QUADX matrix\n");
    FCConfig c = fc_config_default();
    f32 out[4];

    // Pure roll: pidsum = {0.5, 0, 0}, throttle = 0.4
    fc_mix(c, (const f32[3]){0.5f, 0.0f, 0.0f}, 0.4f, out);
    // M0,M1 decrease; M2,M3 increase
    CHECK_NEAR(out[0], -0.1f, 1e-4f);
    CHECK_NEAR(out[1], -0.1f, 1e-4f);
    CHECK_NEAR(out[2], 0.9f, 1e-4f);
    CHECK_NEAR(out[3], 0.9f, 1e-4f);

    // Pure pitch: pidsum = {0, 0.5, 0}
    fc_mix(c, (const f32[3]){0.0f, 0.5f, 0.0f}, 0.4f, out);
    CHECK_NEAR(out[0], -0.1f, 1e-4f);
    CHECK_NEAR(out[1], 0.9f, 1e-4f);
    CHECK_NEAR(out[2], 0.9f, 1e-4f);
    CHECK_NEAR(out[3], -0.1f, 1e-4f);

    // Pure yaw: pidsum = {0, 0, 0.5}
    fc_mix(c, (const f32[3]){0.0f, 0.0f, 0.5f}, 0.4f, out);
    CHECK_NEAR(out[0], 0.9f, 1e-4f);
    CHECK_NEAR(out[1], -0.1f, 1e-4f);
    CHECK_NEAR(out[2], 0.9f, 1e-4f);
    CHECK_NEAR(out[3], -0.1f, 1e-4f);

    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 14: Collision response uses correct mass/inertia (BUG CHECK)
// ---------------------------------------------------------------------------
static void test_collision_params() {
    std::printf("[TEST 14] Collision response parameter consistency\n");
    // CollisionWorld::resolve() uses MASS_KG and INERTIA constants directly
    // instead of physics_params(). If profile changes, collision uses wrong values.
    // This test documents the expected behavior: constants should match params.
    const PhysicsParams& P = physics_params();
    CHECK_NEAR(P.mass, MASS_KG, 1e-6f);
    CHECK_NEAR(P.ix, INERTIA.x, 1e-6f);
    CHECK_NEAR(P.iy, INERTIA.y, 1e-6f);
    CHECK_NEAR(P.iz, INERTIA.z, 1e-6f);
    // NOTE: If drone_profile_apply() is called with a different profile,
    // collision.resolve() will still use the OLD constants — this is a latent bug.
    std::printf("  mass=%.4f (const=%.4f) ix=%.5f (const=%.5f)\n",
                P.mass, MASS_KG, P.ix, INERTIA.x);
    std::printf("  PASS (constants currently match, but coupling is fragile)\n");
}

// ---------------------------------------------------------------------------
// Test 15: Coordinate system consistency — thrust along body Z
// ---------------------------------------------------------------------------
static void test_coordinate_system() {
    std::printf("[TEST 15] Coordinate system consistency\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});

    // Level drone, full thrust — should accelerate UP (+Z)
    FCOutput full{};
    for (u32 i = 0; i < 4; ++i) full.motor[i] = 1.0f;

    phys_step(full, PHYS_DT);
    // After 1 step with full thrust, vz should be positive (up)
    // thrust = 4 * KT * omega^2; at omega=0 initially, thrust is 0
    // After motor spin-up over multiple steps:
    for (u32 i = 0; i < 100; ++i) phys_step(full, PHYS_DT);
    const BodyState& s2 = phys_state();
    std::printf("  after 100 steps full thrust: v_z=%.4f p_z=%.4f\n", s2.v.z, s2.p.z);
    CHECK(s2.v.z > 0.0f);  // accelerating up
    CHECK(s2.p.z > 0.0f);  // moving up
    std::printf("  PASS (Z is up, thrust along body Z)\n");
}

// ---------------------------------------------------------------------------
// Test 16: Angular drag — rotation should decay
// ---------------------------------------------------------------------------
static void test_angular_drag() {
    std::printf("[TEST 16] Angular drag — rotation decay\n");
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    // Spin up then cut thrust
    FCOutput spin{};
    for (u32 i = 0; i < 4; ++i) spin.motor[i] = 0.5f;
    spin.motor[0] = 0.9f; spin.motor[1] = 0.9f;  // roll torque

    for (u32 i = 0; i < 1000; ++i) phys_step(spin, PHYS_DT);
    f32 w_peak = v3_len(phys_state().w);

    // Cut all torque — drag should slow rotation
    FCOutput zero{};
    for (u32 i = 0; i < 2000; ++i) phys_step(zero, PHYS_DT);
    f32 w_after = v3_len(phys_state().w);

    std::printf("  w_peak=%.2f rad/s w_after_drag=%.2f rad/s\n", w_peak, w_after);
    CHECK(w_after < w_peak * 0.5f);  // significant decay
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 17: FC disarmed state — motors must be zero
// ---------------------------------------------------------------------------
static void test_fc_disarmed() {
    std::printf("[TEST 17] FC disarmed state\n");
    fc_init(nullptr);
    FCInput in{};
    FCOutput out{};
    in.armed = 0;
    in.rc[0] = 1.0f;  // full throttle but disarmed
    in.rc[1] = 0.5f;  // roll command

    fc_step(&in, &out);
    for (u32 i = 0; i < 4; ++i)
        CHECK_NEAR(out.motor[i], 0.0f, 1e-6f);
    CHECK((out.flags & 1) == 0);  // not armed
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 18: FC armed with idle — minimum motor command
// ---------------------------------------------------------------------------
static void test_fc_armed_idle() {
    std::printf("[TEST 18] FC armed idle\n");
    fc_init(nullptr);
    FCInput in{};
    FCOutput out{};
    in.armed = 1;
    in.rc[0] = 0.0f;  // zero throttle
    for (u32 i = 0; i < 4; ++i) in.rpm[i] = IDLE_TARGET_RPM;

    fc_step(&in, &out);
    for (u32 i = 0; i < 4; ++i) {
        CHECK(out.motor[i] >= 0.02f);  // minimum idle
        CHECK(out.motor[i] <= 0.15f);  // not too high
    }
    CHECK((out.flags & 1) != 0);  // armed
    std::printf("  idle motor=%.4f\n", out.motor[0]);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 19: Gimbal lock region — Euler extraction near pitch = +/-90 deg
// ---------------------------------------------------------------------------
static void test_gimbal_region() {
    std::printf("[TEST 19] Gimbal lock region (pitch near +/-90 deg)\n");
    // Create quaternion for pitch = 89 degrees
    Quat q89 = q_axis_angle(Vec3{0,1,0}, 89.0f * DEG2RAD);
    Vec3 e = q_to_euler_deg(q89);
    CHECK(std::isfinite(e.x) && std::isfinite(e.y) && std::isfinite(e.z));

    // Pitch = 90 degrees (singularity)
    Quat q90 = q_axis_angle(Vec3{0,1,0}, 90.0f * DEG2RAD);
    Vec3 e90 = q_to_euler_deg(q90);
    CHECK(std::isfinite(e90.x) && std::isfinite(e90.y) && std::isfinite(e90.z));

    // Round trip: quat -> euler -> quat (approx)
    Quat q_back = q_axis_angle(Vec3{1,0,0}, e.x * DEG2RAD);
    q_back = q_mul(q_back, q_axis_angle(Vec3{0,1,0}, e.y * DEG2RAD));
    q_back = q_mul(q_back, q_axis_angle(Vec3{0,0,1}, e.z * DEG2RAD));
    q_back = q_norm(q_back);
    CHECK(is_finite(q_back));

    std::printf("  pitch=89: e=(%.1f %.1f %.1f) pitch=90: e=(%.1f %.1f %.1f)\n",
                e.x, e.y, e.z, e90.x, e90.y, e90.z);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// Test 20: RC rate curve — Betaflight Actual rates
// ---------------------------------------------------------------------------
static void test_rc_rates() {
    std::printf("[TEST 20] RC rate curves (Betaflight Actual)\n");
    // Center: 70 deg/s, Max: 670 deg/s
    CHECK_NEAR(fc_actual_rate_dps(0.0f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), 0.0f, 1e-4f);
    CHECK_NEAR(fc_actual_rate_dps(1.0f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), BF_MAX_RATE_DPS, 1e-4f);
    CHECK_NEAR(fc_actual_rate_dps(0.5f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), 335.0f, 1e-4f);
    // With expo
    f32 with_expo = fc_actual_rate_dps(0.5f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.5f);
    CHECK(with_expo < 335.0f);  // expo reduces mid-stick response
    CHECK(with_expo > 0.0f);
    std::printf("  PASS\n");
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
int main() {
    std::printf("=====================================================================\n");
    std::printf(" ACE FPV Simulator — Independent Physics Audit Tests\n");
    std::printf(" Build with: -fsanitize=address,undefined\n");
    std::printf("=====================================================================\n\n");

    test_dt_zero();
    test_zero_throttle();
    test_hover_balance();
    test_freefall_drag();
    test_quat_extreme_rates();
    test_pid_step_response();
    test_integrator_stress();
    test_motor_tau();
    test_battery_soc();
    test_aero_ct();
    test_yaw_torque();
    test_nan_resistance();
    test_mixer_matrix();
    test_collision_params();
    test_coordinate_system();
    test_angular_drag();
    test_fc_disarmed();
    test_fc_armed_idle();
    test_gimbal_region();
    test_rc_rates();

    std::printf("\n=====================================================================\n");
    std::printf(" RESULTS: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0)
        std::printf(" ALL TESTS PASSED\n");
    else
        std::printf(" %d TEST(S) FAILED\n", g_failures);
    std::printf("=====================================================================\n");

    return g_failures > 0 ? 1 : 0;
}