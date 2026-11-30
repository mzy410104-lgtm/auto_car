#include "speed_pid.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void expect_stop(const SpeedPID *pi, SpeedPID_Fault fault)
{
    assert(pi->fault == fault);
    assert(pi->pwm_us == SPEED_PID_NEUTRAL_US);
    assert(pi->target_mmps == 0U);
    assert(pi->proportional_us == 0.0f);
    assert(pi->integral_us == 0.0f);
    assert(pi->derivative_us == 0.0f);
    assert(!pi->has_measurement);
}

static void test_modes_and_gains(void)
{
    SpeedPID p_only, pi;
    SpeedPID_Init(&p_only);
    SpeedPID_Init(&pi);
    expect_stop(&p_only, SPEED_PID_OK);
    assert(p_only.ki_milli == 0U);
    assert(p_only.kd_milli == 0U);
    assert(!SpeedPID_SetTarget(&p_only, 99U, 0U));
    assert(!SpeedPID_SetTarget(&p_only, 201U, 0U));
    assert(!SpeedPID_SetGains(&pi, 0U, 0U, 50U));
    assert(!SpeedPID_SetGains(&pi, 600U, 1001U, 0U));
    assert(!SpeedPID_SetGains(&pi, 600U, 0U, 1001U));
    assert(SpeedPID_SetGains(&pi, 600U, 400U, 0U));
    assert(SpeedPID_SetTarget(&pi, 100U, 0U));
    assert(SpeedPID_SetTarget(&p_only, 100U, 0U));
    assert(!SpeedPID_SetGains(&pi, 100U, 100U, 50U));
    SpeedPID_Step(&pi, 0U, 90.0f, 90.0f);
    assert(pi.pwm_us == SPEED_PID_NEUTRAL_US);

    for (uint32_t ms = 100U; ms <= 800U; ms += 100U)
    {
        assert(SpeedPID_SetTarget(&pi, 100U, ms));
        assert(SpeedPID_SetTarget(&p_only, 100U, ms));
        SpeedPID_Step(&pi, ms, 85.0f, 95.0f);
        SpeedPID_Step(&p_only, ms, 85.0f, 95.0f);
    }
    assert(pi.measured_mmps == 90.0f);
    assert(pi.integral_us > 0.0f && pi.pwm_us > p_only.pwm_us);
    SpeedPID_Stop(&pi);
    expect_stop(&pi, SPEED_PID_OK);
    assert(pi.ki_milli == 400U);
}

static void test_derivative_on_measurement(void)
{
    SpeedPID pid;
    SpeedPID_Init(&pid);
    assert(SpeedPID_SetGains(&pid, 600U, 200U, 100U));
    assert(SpeedPID_SetTarget(&pid, 140U, 0U));
    SpeedPID_Step(&pid, 100U, 123.0f, 127.0f);
    assert(pid.derivative_us == 0.0f);
    assert(pid.proportional_us > 0.0f && pid.integral_us > 0.0f);

    assert(SpeedPID_SetTarget(&pid, 170U, 200U));
    SpeedPID_Step(&pid, 200U, 125.0f, 125.0f);
    assert(pid.derivative_us == 0.0f);
    assert(SpeedPID_SetTarget(&pid, 140U, 300U));
    SpeedPID_Step(&pid, 300U, 130.0f, 130.0f);
    assert(pid.derivative_us < 0.0f && pid.derivative_us > -5.0f);
    float accelerating_us = pid.derivative_us;

    /* With a 200 ms gap, the filtered derivative should decay at constant speed. */
    assert(SpeedPID_SetTarget(&pid, 140U, 500U));
    SpeedPID_Step(&pid, 500U, 130.0f, 130.0f);
    assert(pid.derivative_us > accelerating_us && pid.derivative_us < 0.0f);
    SpeedPID_Step(&pid, 600U, 115.0f, 115.0f);
    assert(pid.derivative_us > 0.0f);

    SpeedPID_Stop(&pid);
    expect_stop(&pid, SPEED_PID_OK);
    assert(pid.kd_milli == 100U);
    assert(SpeedPID_SetTarget(&pid, 140U, 700U));
    SpeedPID_Step(&pid, 800U, 125.0f, 125.0f);
    assert(pid.derivative_us == 0.0f);
}

static void test_saturation(void)
{
    SpeedPID pi;
    SpeedPID_Init(&pi);
    assert(SpeedPID_SetGains(&pi, 1000U, 1000U, 0U));
    assert(SpeedPID_SetTarget(&pi, 200U, 0U));
    for (uint32_t ms = 100U; ms <= 2000U; ms += 100U)
    {
        uint16_t previous_us = pi.pwm_us;
        assert(SpeedPID_SetTarget(&pi, 200U, ms));
        SpeedPID_Step(&pi, ms, 45.0f, 55.0f);
        assert(pi.pwm_us <= previous_us + 10U);
        assert(pi.pwm_us <= SPEED_PID_MAX_PWM_US);
    }
    assert(pi.pwm_us == SPEED_PID_MAX_PWM_US);
    assert(pi.integral_us == 0.0f);
    SpeedPID_Step(&pi, 2100U, 240.0f, 240.0f);
    assert(pi.pwm_us == SPEED_PID_NEUTRAL_US);
}

static void test_pid_output_limits_and_fault_reset(void)
{
    SpeedPID pid;
    SpeedPID_Init(&pid);
    assert(SpeedPID_SetGains(&pid, 1000U, 1000U, 1000U));
    assert(SpeedPID_SetTarget(&pid, 200U, 0U));
    for (uint32_t ms = 100U; ms <= 1000U; ms += 100U)
    {
        assert(SpeedPID_SetTarget(&pid, 200U, ms));
        SpeedPID_Step(&pid, ms, 121.0f, 121.0f);
    }
    assert(pid.pwm_us == SPEED_PID_MAX_PWM_US);
    assert(fabsf(pid.integral_us - 1.0f) < 0.01f);

    SpeedPID_Step(&pid, 1100U, 300.0f, 300.0f);
    assert(pid.derivative_us == -20.0f);
    assert(pid.pwm_us == SPEED_PID_NEUTRAL_US);
    SpeedPID_Step(&pid, 1200U, 30.0f, 30.0f);
    assert(pid.derivative_us == 20.0f);
    assert(pid.pwm_us == SPEED_PID_NEUTRAL_US + 10U);

    SpeedPID_CheckTimeouts(&pid, 1450U);
    expect_stop(&pid, SPEED_PID_STALE_ENCODERS);
    assert(pid.filtered_accel_mmps2 == 0.0f);
}

static void test_missing_or_unexpected_feedback(void)
{
    SpeedPID pi;
    SpeedPID_Init(&pi);
    assert(SpeedPID_SetTarget(&pi, 100U, 0U));
    SpeedPID_CheckTimeouts(&pi, 249U);
    assert(pi.target_mmps == 100U);
    SpeedPID_CheckTimeouts(&pi, 250U);
    expect_stop(&pi, SPEED_PID_STALE_ENCODERS);
    assert(!SpeedPID_SetTarget(&pi, 100U, 300U));

    SpeedPID_Init(&pi);
    assert(SpeedPID_SetTarget(&pi, 100U, 0U));
    for (uint32_t ms = 100U; ms <= 1300U; ms += 100U)
    {
        assert(SpeedPID_SetTarget(&pi, 100U, ms));
        SpeedPID_Step(&pi, ms, 0.0f, 60.0f);
    }
    expect_stop(&pi, SPEED_PID_NO_WHEEL_MOTION);

    const float bad_speed[] = {-30.0f, 351.0f, NAN};
    for (unsigned int i = 0; i < sizeof(bad_speed) / sizeof(bad_speed[0]); ++i)
    {
        SpeedPID_Init(&pi);
        assert(SpeedPID_SetTarget(&pi, 100U, 0U));
        SpeedPID_Step(&pi, 100U, 32.0f, bad_speed[i]);
        expect_stop(&pi, SPEED_PID_UNEXPECTED_SPEED);
    }
}

static void test_command_timeout_across_tick_wrap(void)
{
    SpeedPID pi;
    const uint32_t start = UINT32_MAX - 150U;
    SpeedPID_Init(&pi);
    assert(SpeedPID_SetTarget(&pi, 100U, start));
    for (uint32_t elapsed = 100U; elapsed < 500U; elapsed += 100U)
        SpeedPID_Step(&pi, start + elapsed, 25.0f, 25.0f);

    SpeedPID_CheckTimeouts(&pi, start + 499U);
    assert(pi.target_mmps == 100U);
    assert(!SpeedPID_SetTarget(&pi, 100U, start + 500U));
    expect_stop(&pi, SPEED_PID_COMMAND_TIMEOUT);
    assert(!SpeedPID_SetTarget(&pi, 100U, start + 501U));
}

int main(void)
{
    test_modes_and_gains();
    test_derivative_on_measurement();
    test_saturation();
    test_pid_output_limits_and_fault_reset();
    test_missing_or_unexpected_feedback();
    test_command_timeout_across_tick_wrap();
    puts("Speed PID tests passed.");
    return 0;
}
