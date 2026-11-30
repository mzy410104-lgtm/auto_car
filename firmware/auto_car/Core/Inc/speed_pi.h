#ifndef SPEED_PI_H
#define SPEED_PI_H

#include <stdbool.h>
#include <stdint.h>

#define SPEED_PI_MIN_MMPS            100U
#define SPEED_PI_MAX_MMPS            200U
#define SPEED_PI_NEUTRAL_US          1500U
#define SPEED_PI_MAX_PWM_US          1580U
#define SPEED_PI_COMMAND_TIMEOUT_MS 500U
#define SPEED_PI_SAMPLE_TIMEOUT_MS  250U
#define SPEED_PI_MAX_GAIN_MILLI      1000U

typedef enum
{
    SPEED_PI_OK = 0,
    SPEED_PI_COMMAND_TIMEOUT,
    SPEED_PI_STALE_ENCODERS,
    SPEED_PI_UNEXPECTED_SPEED,
    SPEED_PI_NO_WHEEL_MOTION
} SpeedPI_Fault;

typedef struct
{
    uint16_t kp_milli;
    uint16_t ki_milli;
    uint16_t target_mmps;
    uint16_t pwm_us;
    float integral_us;
    float measured_mmps;
    uint32_t command_ms;
    uint32_t sample_ms;
    uint32_t left_motion_ms;
    uint32_t right_motion_ms;
    SpeedPI_Fault fault;
} SpeedPI;

void SpeedPI_Init(SpeedPI *pi);
void SpeedPI_Stop(SpeedPI *pi);
bool SpeedPI_SetGains(SpeedPI *pi, uint16_t kp_milli, uint16_t ki_milli);
bool SpeedPI_SetTarget(SpeedPI *pi, uint16_t target_mmps, uint32_t now_ms);
void SpeedPI_CheckTimeouts(SpeedPI *pi, uint32_t now_ms);
void SpeedPI_Step(SpeedPI *pi, uint32_t sample_ms, float left_mmps, float right_mmps);
const char *SpeedPI_FaultName(SpeedPI_Fault fault);

#endif
