#include "speed_pid.h"

#define PWM_RISE_US_PER_SAMPLE  10U
#define NO_MOTION_TIMEOUT_MS    1200U
#define WHEEL_MOVING_MMPS      10.0f
#define WHEEL_REVERSE_MMPS    (-20.0f)
#define WHEEL_OVERSPEED_MMPS 350.0f
#define DERIVATIVE_FILTER_MS   150.0f
#define DERIVATIVE_MAX_US       20.0f

static float clamp(float value, float lower, float upper)
{
    if (value < lower)
        return lower;
    if (value > upper)
        return upper;
    return value;
}

void SpeedPID_Init(SpeedPID *pi)
{
    SpeedPID initial = {0};
    initial.kp_milli = 600U;
    initial.pwm_us = SPEED_PID_NEUTRAL_US;
    *pi = initial;
}

void SpeedPID_Stop(SpeedPID *pi)
{
    pi->target_mmps = 0U;
    pi->pwm_us = SPEED_PID_NEUTRAL_US;
    pi->proportional_us = 0.0f;
    pi->integral_us = 0.0f;
    pi->derivative_us = 0.0f;
    pi->measured_mmps = 0.0f;
    pi->filtered_accel_mmps2 = 0.0f;
    pi->has_measurement = false;
}

bool SpeedPID_SetGains(SpeedPID *pi, uint16_t kp_milli, uint16_t ki_milli, uint16_t kd_milli)
{
    if (pi->target_mmps != 0U || kp_milli > SPEED_PID_MAX_GAIN_MILLI ||
        ki_milli > SPEED_PID_MAX_GAIN_MILLI || kd_milli > SPEED_PID_MAX_GAIN_MILLI ||
        (kp_milli == 0U && ki_milli == 0U))
        return false;

    pi->kp_milli = kp_milli;
    pi->ki_milli = ki_milli;
    pi->kd_milli = kd_milli;
    return true;
}

bool SpeedPID_SetTarget(SpeedPID *pi, uint16_t target_mmps, uint32_t now_ms)
{
    SpeedPID_CheckTimeouts(pi, now_ms);
    if (target_mmps < SPEED_PID_MIN_MMPS || target_mmps > SPEED_PID_MAX_MMPS ||
        pi->fault != SPEED_PID_OK)
        return false;

    if (pi->target_mmps == 0U)
    {
        pi->sample_ms = now_ms;
        pi->left_motion_ms = now_ms;
        pi->right_motion_ms = now_ms;
    }

    pi->target_mmps = target_mmps;
    pi->command_ms = now_ms;
    return true;
}

static void stop_with_fault(SpeedPID *pi, SpeedPID_Fault fault)
{
    SpeedPID_Stop(pi);
    pi->fault = fault;
}

void SpeedPID_CheckTimeouts(SpeedPID *pi, uint32_t now_ms)
{
    if (pi->target_mmps == 0U)
        return;

    if (now_ms - pi->command_ms >= SPEED_PID_COMMAND_TIMEOUT_MS)
        stop_with_fault(pi, SPEED_PID_COMMAND_TIMEOUT);
    else if (now_ms - pi->sample_ms >= SPEED_PID_SAMPLE_TIMEOUT_MS)
        stop_with_fault(pi, SPEED_PID_STALE_ENCODERS);
}

void SpeedPID_Step(SpeedPID *pi, uint32_t sample_ms, float left_mmps, float right_mmps)
{
    const float max_drive_us = (float)(SPEED_PID_MAX_PWM_US - SPEED_PID_NEUTRAL_US);
    const uint32_t dt_ms = sample_ms - pi->sample_ms;
    float measured_mmps;
    float error_mmps;
    float next_integral_us;
    float allowed_drive_us;
    float pd_us;
    float drive_us;

    SpeedPID_CheckTimeouts(pi, sample_ms);
    if (pi->target_mmps == 0U || dt_ms == 0U)
        return;
    pi->sample_ms = sample_ms;

    if (!(left_mmps >= WHEEL_REVERSE_MMPS && left_mmps <= WHEEL_OVERSPEED_MMPS &&
          right_mmps >= WHEEL_REVERSE_MMPS && right_mmps <= WHEEL_OVERSPEED_MMPS))
    {
        stop_with_fault(pi, SPEED_PID_UNEXPECTED_SPEED);
        return;
    }

    if (pi->pwm_us == SPEED_PID_NEUTRAL_US || left_mmps >= WHEEL_MOVING_MMPS)
        pi->left_motion_ms = sample_ms;
    if (pi->pwm_us == SPEED_PID_NEUTRAL_US || right_mmps >= WHEEL_MOVING_MMPS)
        pi->right_motion_ms = sample_ms;
    if (sample_ms - pi->left_motion_ms >= NO_MOTION_TIMEOUT_MS ||
        sample_ms - pi->right_motion_ms >= NO_MOTION_TIMEOUT_MS)
    {
        stop_with_fault(pi, SPEED_PID_NO_WHEEL_MOTION);
        return;
    }

    measured_mmps = (left_mmps + right_mmps) * 0.5f;
    if (pi->has_measurement)
    {
        /* Differentiate wheel speed so a setpoint step does not kick the output. */
        float accel_mmps2 = (measured_mmps - pi->measured_mmps) * 1000.0f / (float)dt_ms;
        float alpha = (float)dt_ms / (DERIVATIVE_FILTER_MS + (float)dt_ms);
        pi->filtered_accel_mmps2 += alpha * (accel_mmps2 - pi->filtered_accel_mmps2);
    }
    pi->has_measurement = true;
    pi->measured_mmps = measured_mmps;
    error_mmps = (float)pi->target_mmps - pi->measured_mmps;
    pi->proportional_us = (float)pi->kp_milli * 0.001f * error_mmps;
    pi->derivative_us = clamp(-(float)pi->kd_milli * 0.001f * pi->filtered_accel_mmps2,
                              -DERIVATIVE_MAX_US, DERIVATIVE_MAX_US);
    pd_us = pi->proportional_us + pi->derivative_us;
    next_integral_us = clamp(pi->integral_us + (float)pi->ki_milli * 0.000001f *
                            error_mmps * (float)dt_ms, 0.0f, max_drive_us);
    allowed_drive_us = clamp((float)(pi->pwm_us - SPEED_PID_NEUTRAL_US +
                                   PWM_RISE_US_PER_SAMPLE), 0.0f, max_drive_us);
    /* Limit new accumulation to the available PWM margin. Allow it to unwind. */
    if (next_integral_us > pi->integral_us)
        next_integral_us = clamp(allowed_drive_us - pd_us, pi->integral_us, next_integral_us);
    pi->integral_us = next_integral_us;

    drive_us = clamp(pd_us + pi->integral_us, 0.0f, allowed_drive_us);
    pi->pwm_us = SPEED_PID_NEUTRAL_US + (uint16_t)(drive_us + 0.5f);
}

const char *SpeedPID_FaultName(SpeedPID_Fault fault)
{
    switch (fault)
    {
    case SPEED_PID_OK:               return "NONE";
    case SPEED_PID_COMMAND_TIMEOUT:  return "COMMAND_TIMEOUT";
    case SPEED_PID_STALE_ENCODERS:   return "STALE_ENCODERS";
    case SPEED_PID_UNEXPECTED_SPEED: return "UNEXPECTED_SPEED";
    case SPEED_PID_NO_WHEEL_MOTION:  return "NO_WHEEL_MOTION";
    }
    return "UNKNOWN";
}
