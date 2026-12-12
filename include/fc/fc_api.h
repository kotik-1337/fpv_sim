#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Контракт FC (TASK-07). Реализация появится в src/fc/. */
typedef struct FCConfig {
    float p[3], i[3], d[3], f[3];
    float gyro_lpf_hz, dterm_lpf_hz;
    float rates[3];
    float rc_expo[3], rc_center[3];
    uint8_t motor_order[4];
    uint8_t props_out;
} FCConfig;

typedef struct FCInput {
    float gyro[3];       // рад/с, body frame
    float rc[4];         // throttle 0..1, R/P/Y -1..1 (сырые стики)
    float vbat;          // В, pack
    float rpm[4];        // обороты моторов (для dynamic notch и idle)
    uint8_t armed;       // 0 = DISARMED (моторы 0), 1 = ARMED (есть холостой)
    uint32_t tick;
} FCInput;

typedef struct FCOutput {
    float motor[4];
    float pidsum[3];
    uint16_t flags;
} FCOutput;

void fc_init(const FCConfig* cfg);
void fc_step(const FCInput* in, FCOutput* out);
void fc_reset(void);
void fc_set_pid(const FCConfig* cfg);
void fc_get_config(FCConfig* cfg);
float fc_get_rpm_estimate(uint8_t motor);
void fc_debug_terms(float p[3], float i[3], float d[3], float f[3]);

#ifdef __cplusplus
}
#endif
