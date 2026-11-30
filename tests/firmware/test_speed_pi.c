#include "speed_pi.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void expect_stop(const SpeedPI *pi, SpeedPI_Fault fault)
{
    assert(pi->fault == fault);
    assert(pi->pwm_us == SPEED_PI_NEUTRAL_US);
    assert(pi->target_mmps == 0U);
    assert(pi->integral_us == 0.0f);
}

static void test_modes_and_gains(void)
{
    SpeedPI p_only, pi;
    SpeedPI_Init(&p_only);
    SpeedPI_Init(&pi);
    expect_stop(&p_only, SPEED_PI_OK);
    assert(p_only.ki_milli == 0U);
    assert(!SpeedPI_SetTarget(&p_only, 99U, 0U));
    assert(!SpeedPI_SetTarget(&p_only, 201U, 0U));
    assert(!SpeedPI_SetGains(&pi, 0U, 0U));
    assert(!SpeedPI_SetGains(&pi, 600U, 1001U));
    assert(SpeedPI_SetGains(&pi, 600U, 400U));
    assert(SpeedPI_SetTarget(&pi, 100U, 0U));
    assert(SpeedPI_SetTarget(&p_only, 100U, 0U));
    assert(!SpeedPI_SetGains(&pi, 100U, 100U));
    SpeedPI_Step(&pi, 0U, 90.0f, 90.0f);
    assert(pi.pwm_us == SPEED_PI_NEUTRAL_US);

    for (uint32_t ms = 100U; ms <= 800U; ms += 100U)
    {
        assert(SpeedPI_SetTarget(&pi, 100U, ms));
        assert(SpeedPI_SetTarget(&p_only, 100U, ms));
        SpeedPI_Step(&pi, ms, 85.0f, 95.0f);
        SpeedPI_Step(&p_only, ms, 85.0f, 95.0f);
    }
    assert(pi.measured_mmps == 90.0f);
    assert(pi.integral_us > 0.0f && pi.pwm_us > p_only.pwm_us);
    SpeedPI_Stop(&pi);
    expect_stop(&pi, SPEED_PI_OK);
    assert(pi.ki_milli == 400U);
}

static void test_saturation(void)
{
    SpeedPI pi;
    SpeedPI_Init(&pi);
    assert(SpeedPI_SetGains(&pi, 1000U, 1000U));
    assert(SpeedPI_SetTarget(&pi, 200U, 0U));
    for (uint32_t ms = 100U; ms <= 2000U; ms += 100U)
    {
        uint16_t previous_us = pi.pwm_us;
        assert(SpeedPI_SetTarget(&pi, 200U, ms));
        SpeedPI_Step(&pi, ms, 45.0f, 55.0f);
        assert(pi.pwm_us <= previous_us + 10U);
        assert(pi.pwm_us <= SPEED_PI_MAX_PWM_US);
    }
    assert(pi.pwm_us == SPEED_PI_MAX_PWM_US);
    assert(pi.integral_us == 0.0f);
    SpeedPI_Step(&pi, 2100U, 240.0f, 240.0f);
    assert(pi.pwm_us == SPEED_PI_NEUTRAL_US);
}

static void test_missing_or_unexpected_feedback(void)
{
    SpeedPI pi;
    SpeedPI_Init(&pi);
    assert(SpeedPI_SetTarget(&pi, 100U, 0U));
    SpeedPI_CheckTimeouts(&pi, 249U);
    assert(pi.target_mmps == 100U);
    SpeedPI_CheckTimeouts(&pi, 250U);
    expect_stop(&pi, SPEED_PI_STALE_ENCODERS);
    assert(!SpeedPI_SetTarget(&pi, 100U, 300U));

    SpeedPI_Init(&pi);
    assert(SpeedPI_SetTarget(&pi, 100U, 0U));
    for (uint32_t ms = 100U; ms <= 1300U; ms += 100U)
    {
        assert(SpeedPI_SetTarget(&pi, 100U, ms));
        SpeedPI_Step(&pi, ms, 0.0f, 60.0f);
    }
    expect_stop(&pi, SPEED_PI_NO_WHEEL_MOTION);

    const float bad_speed[] = {-30.0f, 351.0f, NAN};
    for (unsigned int i = 0; i < sizeof(bad_speed) / sizeof(bad_speed[0]); ++i)
    {
        SpeedPI_Init(&pi);
        assert(SpeedPI_SetTarget(&pi, 100U, 0U));
        SpeedPI_Step(&pi, 100U, 32.0f, bad_speed[i]);
        expect_stop(&pi, SPEED_PI_UNEXPECTED_SPEED);
    }
}

static void test_command_timeout_across_tick_wrap(void)
{
    SpeedPI pi;
    const uint32_t start = UINT32_MAX - 150U;
    SpeedPI_Init(&pi);
    assert(SpeedPI_SetTarget(&pi, 100U, start));
    for (uint32_t elapsed = 100U; elapsed < 500U; elapsed += 100U)
        SpeedPI_Step(&pi, start + elapsed, 25.0f, 25.0f);

    SpeedPI_CheckTimeouts(&pi, start + 499U);
    assert(pi.target_mmps == 100U);
    assert(!SpeedPI_SetTarget(&pi, 100U, start + 500U));
    expect_stop(&pi, SPEED_PI_COMMAND_TIMEOUT);
    assert(!SpeedPI_SetTarget(&pi, 100U, start + 501U));
}

int main(void)
{
    test_modes_and_gains();
    test_saturation();
    test_missing_or_unexpected_feedback();
    test_command_timeout_across_tick_wrap();
    puts("Speed PI tests passed.");
    return 0;
}
