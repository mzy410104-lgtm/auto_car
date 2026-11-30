#ifndef SPEED_PID_H
#define SPEED_PID_H

#include <stdbool.h>
#include <stdint.h>

#define SPEED_PID_MIN_MMPS            100U
#define SPEED_PID_MAX_MMPS            200U
#define SPEED_PID_NEUTRAL_US          1500U
#define SPEED_PID_MAX_PWM_US          1580U
#define SPEED_PID_COMMAND_TIMEOUT_MS 500U
#define SPEED_PID_SAMPLE_TIMEOUT_MS  250U
#define SPEED_PID_MAX_GAIN_MILLI      1000U

typedef enum
{
    SPEED_PID_OK = 0,
    SPEED_PID_COMMAND_TIMEOUT,
    SPEED_PID_STALE_ENCODERS,
    SPEED_PID_UNEXPECTED_SPEED,
    SPEED_PID_NO_WHEEL_MOTION
} SpeedPID_Fault;

typedef struct
{
    uint16_t kp_milli;
    uint16_t ki_milli;
    uint16_t kd_milli;
    uint16_t target_mmps;
    uint16_t pwm_us;
    float proportional_us;
    float integral_us;
    float derivative_us;
    float measured_mmps;
    float filtered_accel_mmps2;
    bool has_measurement;
    uint32_t command_ms;
    uint32_t sample_ms;
    uint32_t left_motion_ms;
    uint32_t right_motion_ms;
    SpeedPID_Fault fault;
} SpeedPID;

void SpeedPID_Init(SpeedPID *pi);
void SpeedPID_Stop(SpeedPID *pi);
bool SpeedPID_SetGains(SpeedPID *pi, uint16_t kp_milli, uint16_t ki_milli, uint16_t kd_milli);
bool SpeedPID_SetTarget(SpeedPID *pi, uint16_t target_mmps, uint32_t now_ms);
void SpeedPID_CheckTimeouts(SpeedPID *pi, uint32_t now_ms);
void SpeedPID_Step(SpeedPID *pi, uint32_t sample_ms, float left_mmps, float right_mmps);
const char *SpeedPID_FaultName(SpeedPID_Fault fault);

#endif
