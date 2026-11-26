/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "board_config.h"
#include "fire_alarm.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_tests_run    = 0;
static int g_tests_failed = 0;

#define ASSERT_TRUE(expr)                                                      \
    do {                                                                       \
        if (!(expr)) {                                                         \
            (void)fprintf(stderr, "  FAIL [%s:%d]: %s\n",                      \
                          __FILE__, __LINE__, #expr);                          \
            return false;                                                      \
        }                                                                      \
    } while (0)

#define ASSERT_EQ_INT(expected, actual)                                        \
    do {                                                                       \
        long long _exp = (long long)(expected);                                \
        long long _act = (long long)(actual);                                  \
        if (_exp != _act) {                                                    \
            (void)fprintf(stderr, "  FAIL [%s:%d]: expected %lld, got %lld\n", \
                          __FILE__, __LINE__, _exp, _act);                     \
            return false;                                                      \
        }                                                                      \
    } while (0)

#define RUN_TEST(fn)                                                           \
    do {                                                                       \
        g_tests_run++;                                                         \
        if (fn()) {                                                            \
            (void)printf("[PASS] %s\n", #fn);                                  \
        } else {                                                               \
            g_tests_failed++;                                                  \
            (void)printf("[FAIL] %s\n", #fn);                                  \
        }                                                                      \
    } while (0)

static bool test_initial_state(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    ASSERT_EQ_INT(FIRE_STATE_NORMAL, ctx.state);
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);
    return true;
}

static bool test_adc_conversions_and_thresholds(void)
{
    /* Voltage conversion */
    ASSERT_EQ_INT(0, fire_alarm_adc_to_mv(0U));
    ASSERT_EQ_INT(161, fire_alarm_adc_to_mv(200U));
    ASSERT_EQ_INT(749, fire_alarm_adc_to_mv(930U));
    ASSERT_EQ_INT(3142, fire_alarm_adc_to_mv(3900U));
    ASSERT_EQ_INT(3300, fire_alarm_adc_to_mv(4095U));
    ASSERT_EQ_INT(3300, fire_alarm_adc_to_mv(5000U)); /* Clamped above 12-bit max */

    /* Smoke scaling: 200 mV -> 0 ppm, 3000 mV -> 1000 ppm */
    ASSERT_EQ_INT(0, fire_alarm_adc_to_smoke_ppm(0U));
    ASSERT_EQ_INT(0, fire_alarm_adc_to_smoke_ppm(200U));
    ASSERT_EQ_INT(0, fire_alarm_adc_to_smoke_ppm(249U));    /* 200 mV */
    ASSERT_EQ_INT(299, fire_alarm_adc_to_smoke_ppm(1290U)); /* 1039 mV: just below 300 ppm */
    ASSERT_EQ_INT(300, fire_alarm_adc_to_smoke_ppm(1291U)); /* 1040 mV: exact 300 ppm */
    ASSERT_EQ_INT(432, fire_alarm_adc_to_smoke_ppm(1750U)); /* 1410 mV */
    ASSERT_EQ_INT(1000, fire_alarm_adc_to_smoke_ppm(3723U)); /* 3000 mV */
    ASSERT_EQ_INT(1000, fire_alarm_adc_to_smoke_ppm(3900U)); /* Clamped at 1000 ppm */

    /* TMP36 temperature scaling: 500 mV offset, 10 mV/C (0.1 C fixed-point) */
    ASSERT_EQ_INT(-339, fire_alarm_adc_to_temp_deci_c(200U));  /* -33.9 C */
    ASSERT_EQ_INT(-259, fire_alarm_adc_to_temp_deci_c(300U));  /* -25.9 C */
    ASSERT_EQ_INT(-1, fire_alarm_adc_to_temp_deci_c(620U));    /*  -0.1 C */
    ASSERT_EQ_INT(0, fire_alarm_adc_to_temp_deci_c(621U));     /*   0.0 C */
    ASSERT_EQ_INT(249, fire_alarm_adc_to_temp_deci_c(930U));   /*  24.9 C */
    ASSERT_EQ_INT(549, fire_alarm_adc_to_temp_deci_c(1302U));  /*  54.9 C: just below 55.0 C */
    ASSERT_EQ_INT(550, fire_alarm_adc_to_temp_deci_c(1303U));  /*  55.0 C: exact 55.0 C */
    ASSERT_EQ_INT(684, fire_alarm_adc_to_temp_deci_c(1470U));  /*  68.4 C */

    return true;
}

static bool test_live_zero_boundary_values(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    /* Exact valid lower bound (200) */
    fire_sensor_input_t in = {200U, 200U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    /* Exact valid upper bound (3900) for smoke with normal temp (note: smoke=1000 ppm increments streak) */
    in = (fire_sensor_input_t){3900U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);
    ASSERT_EQ_INT(1, ctx.alarm_streak);

    /* Exact valid upper bound (3900) for temp with normal smoke */
    fire_alarm_init(&ctx);
    in = (fire_sensor_input_t){500U, 3900U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);

    /* One below lower bound (199) on smoke */
    in = (fire_sensor_input_t){199U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(ctx.outputs.fault_led_on);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);

    /* One above upper bound (3901) on temp */
    in = (fire_sensor_input_t){500U, 3901U, true};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_TEMP_SENSOR, ctx.fault_mask);

    /* Both sensors faulted simultaneously */
    in = (fire_sensor_input_t){199U, 3901U, true};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT((FAULT_SMOKE_SENSOR | FAULT_TEMP_SENSOR), ctx.fault_mask);

    /* ADC read failure */
    in = (fire_sensor_input_t){500U, 930U, false};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_ADC_READ, ctx.fault_mask);

    /* Recovery to NORMAL */
    in = (fire_sensor_input_t){500U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &in));
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    return true;
}

static bool test_false_alarm_rejection(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    const fire_sensor_input_t high_smoke = {1400U, 930U, true};
    const fire_sensor_input_t normal     = {500U,  930U, true};

    /* 2 consecutive high readings must NOT trigger ALARM */
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(1, ctx.alarm_streak);
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(2, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);

    /* 3rd reading returns to normal -> streak resets to 0 */
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &normal));
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);

    /* 2 high readings followed by single fault with healthy sensor sub-threshold -> FAULT and streak reset */
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(2, ctx.alarm_streak);

    const fire_sensor_input_t single_fault_cool = {100U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &single_fault_cool));
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);

    /* 2 high readings followed by total sensor failure -> FAULT and streak reset */
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &high_smoke));
    ASSERT_EQ_INT(2, ctx.alarm_streak);

    const fire_sensor_input_t both_fault = {100U, 4000U, true};
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &both_fault));
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);

    return true;
}

static bool test_exact_threshold_alarm_smoke_and_temp(void)
{
    fire_alarm_ctx_t ctx;

    /* Smoke just below threshold (299 ppm) never triggers alarm */
    fire_alarm_init(&ctx);
    const fire_sensor_input_t smoke_299 = {1290U, 930U, true};
    for (int i = 0; i < 5; i++) {
        ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &smoke_299));
        ASSERT_EQ_INT(0, ctx.alarm_streak);
    }

    /* Smoke at exact threshold (300 ppm) triggers on 3rd consecutive reading */
    const fire_sensor_input_t smoke_300 = {1291U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &smoke_300));
    ASSERT_EQ_INT(1, ctx.alarm_streak);
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &smoke_300));
    ASSERT_EQ_INT(2, ctx.alarm_streak);
    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &smoke_300));
    ASSERT_EQ_INT(3, ctx.alarm_streak);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    /* Temperature just below threshold (54.9 C) never triggers alarm */
    fire_alarm_init(&ctx);
    const fire_sensor_input_t temp_549 = {500U, 1302U, true};
    for (int i = 0; i < 5; i++) {
        ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &temp_549));
        ASSERT_EQ_INT(0, ctx.alarm_streak);
    }

    /* Temperature at exact threshold (55.0 C) triggers on 3rd consecutive reading */
    const fire_sensor_input_t temp_550 = {500U, 1303U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &temp_550));
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &temp_550));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &temp_550));
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);

    return true;
}

static bool test_latched_alarm_and_reset_behavior(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    const fire_sensor_input_t fire_in   = {1750U, 1470U, true};
    const fire_sensor_input_t normal_in = {500U,  930U,  true};

    /* Reset in NORMAL is ignored */
    ASSERT_EQ_INT(FIRE_RESET_NOT_IN_ALARM, fire_alarm_try_reset(&ctx, &normal_in));

    /* Trigger ALARM */
    for (int i = 0; i < 3; i++) {
        (void)fire_alarm_process_sample(&ctx, &fire_in);
    }
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);

    /* Values return to normal -> ALARM remains latched */
    for (int i = 0; i < 5; i++) {
        ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &normal_in));
        ASSERT_TRUE(ctx.outputs.alarm_led_on);
        ASSERT_TRUE(ctx.outputs.buzzer_on);
    }

    /* Reset while fire condition is still active -> rejected, stays ALARM */
    ASSERT_EQ_INT(FIRE_RESET_REJECTED_CONDITION_ACTIVE, fire_alarm_try_reset(&ctx, &fire_in));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);

    /* Reset after fire condition cleared -> transitions to NORMAL */
    ASSERT_EQ_INT(FIRE_RESET_CLEARED_TO_NORMAL, fire_alarm_try_reset(&ctx, &normal_in));
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, ctx.state);
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    return true;
}

static bool test_sensor_disconnect_during_alarm(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    const fire_sensor_input_t fire_in = {1750U, 1470U, true};
    for (int i = 0; i < 3; i++) {
        (void)fire_alarm_process_sample(&ctx, &fire_in);
    }
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);

    /* Smoke wire burns/disconnects during active fire (temp still 68.4 C) */
    const fire_sensor_input_t fault_hot = {50U, 1470U, true};
    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &fault_hot));
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Reset attempted while valid temperature sensor still sees fire -> rejected */
    ASSERT_EQ_INT(FIRE_RESET_REJECTED_CONDITION_ACTIVE, fire_alarm_try_reset(&ctx, &fault_hot));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);

    /* Fire cools down, smoke sensor remains disconnected -> stays ALARM until reset */
    const fire_sensor_input_t fault_cool = {50U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &fault_cool));
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Reset pressed -> alarm cleared, enters FAULT because smoke sensor is still broken */
    ASSERT_EQ_INT(FIRE_RESET_CLEARED_TO_FAULT, fire_alarm_try_reset(&ctx, &fault_cool));
    ASSERT_EQ_INT(FIRE_STATE_FAULT, ctx.state);
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Smoke sensor repaired -> returns to NORMAL */
    const fire_sensor_input_t repaired = {500U, 930U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &repaired));
    ASSERT_EQ_INT(FAULT_NONE, ctx.fault_mask);
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    return true;
}

static bool test_negative_temp_and_telemetry_formatting(void)
{
    fire_alarm_ctx_t ctx;
    char buf[TELEMETRY_BUF_SIZE];

    fire_alarm_init(&ctx);

    /* Sub-zero between -0.9 C and -0.1 C (-0.1 C at ADC 620) must keep minus sign */
    const fire_sensor_input_t minus_zero_one = {500U, 620U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &minus_zero_one));
    ASSERT_EQ_INT(-1, ctx.last_temp_deci_c);

    int len = fire_alarm_format_telemetry(&ctx, 12U, buf, sizeof(buf));
    ASSERT_TRUE(len > 0);
    ASSERT_TRUE(strstr(buf, "[t=0012s]") != NULL);
    ASSERT_TRUE(strstr(buf, "STATE:NORMAL") != NULL);
    ASSERT_TRUE(strstr(buf, "TEMP: -0.1 C") != NULL);
    ASSERT_TRUE(strstr(buf, "FAULT:0x00") != NULL);

    /* Colder negative temperature (-25.9 C at ADC 300) */
    const fire_sensor_input_t cold_in = {500U, 300U, true};
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &cold_in));
    ASSERT_EQ_INT(-259, ctx.last_temp_deci_c);

    len = fire_alarm_format_telemetry(&ctx, 13U, buf, sizeof(buf));
    ASSERT_TRUE(len > 0);
    ASSERT_TRUE(strstr(buf, "TEMP:-25.9 C") != NULL);

    /* Null pointer guard */
    ASSERT_EQ_INT(-1, fire_alarm_format_telemetry(NULL, 0U, buf, sizeof(buf)));
    ASSERT_EQ_INT(-1, fire_alarm_format_telemetry(&ctx, 0U, NULL, sizeof(buf)));
    ASSERT_EQ_INT(-1, fire_alarm_format_telemetry(&ctx, 0U, buf, 0U));

    return true;
}

static bool test_single_sensor_fault_does_not_blind_healthy_sensor(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    /* Smoke sensor broken (<200), healthy temp sensor exceeds 55.0 C (68.4 C) */
    const fire_sensor_input_t smoke_fault_hot_temp = {50U, 1470U, true};

    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &smoke_fault_hot_temp));
    ASSERT_EQ_INT(1, ctx.alarm_streak);
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_TRUE(ctx.outputs.fault_led_on);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);

    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &smoke_fault_hot_temp));
    ASSERT_EQ_INT(2, ctx.alarm_streak);
    ASSERT_TRUE(ctx.outputs.fault_led_on);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);

    /* 3rd consecutive over-threshold sample on healthy temp sensor triggers ALARM */
    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &smoke_fault_hot_temp));
    ASSERT_EQ_INT(3, ctx.alarm_streak);
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Symmetric case: temp sensor shorted (>3900), healthy smoke sensor >= 300 ppm */
    fire_alarm_init(&ctx);
    const fire_sensor_input_t temp_fault_high_smoke = {1500U, 4000U, true};

    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &temp_fault_high_smoke));
    ASSERT_EQ_INT(1, ctx.alarm_streak);
    ASSERT_EQ_INT(FAULT_TEMP_SENSOR, ctx.fault_mask);

    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &temp_fault_high_smoke));
    ASSERT_EQ_INT(2, ctx.alarm_streak);

    ASSERT_EQ_INT(FIRE_STATE_ALARM, fire_alarm_process_sample(&ctx, &temp_fault_high_smoke));
    ASSERT_EQ_INT(3, ctx.alarm_streak);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    return true;
}

static bool test_fail_closed_reset_on_blindness_and_null(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    const fire_sensor_input_t fire_in = {1750U, 1470U, true};
    for (int i = 0; i < 3; i++) {
        (void)fire_alarm_process_sample(&ctx, &fire_in);
    }
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);

    /* NULL input must fail closed and reject reset */
    ASSERT_EQ_INT(FIRE_RESET_REJECTED_CONDITION_ACTIVE, fire_alarm_try_reset(&ctx, NULL));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);

    /* Both sensors faulted must fail closed and reject reset */
    const fire_sensor_input_t both_fault = {50U, 4000U, true};
    ASSERT_EQ_INT(FIRE_RESET_REJECTED_CONDITION_ACTIVE,
                  fire_alarm_try_reset(&ctx, &both_fault));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);
    ASSERT_EQ_INT((FAULT_SMOKE_SENSOR | FAULT_TEMP_SENSOR), ctx.fault_mask);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* ADC failure must fail closed and reject reset */
    const fire_sensor_input_t adc_fail = {500U, 930U, false};
    ASSERT_EQ_INT(FIRE_RESET_REJECTED_CONDITION_ACTIVE,
                  fire_alarm_try_reset(&ctx, &adc_fail));
    ASSERT_EQ_INT(FIRE_STATE_ALARM, ctx.state);
    ASSERT_EQ_INT(FAULT_ADC_READ, ctx.fault_mask);
    ASSERT_TRUE(ctx.outputs.alarm_led_on);
    ASSERT_TRUE(ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Single sensor fault with healthy sensor sub-threshold clears to FAULT */
    const fire_sensor_input_t one_fault_cool = {50U, 930U, true};
    ASSERT_EQ_INT(FIRE_RESET_CLEARED_TO_FAULT,
                  fire_alarm_try_reset(&ctx, &one_fault_cool));
    ASSERT_EQ_INT(FIRE_STATE_FAULT, ctx.state);
    ASSERT_EQ_INT(FAULT_SMOKE_SENSOR, ctx.fault_mask);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    return true;
}

static bool test_corrupted_state_recovery_to_fault(void)
{
    fire_alarm_ctx_t ctx;
    fire_alarm_init(&ctx);

    /* Verify high Hamming-distance enum encodings */
    ASSERT_EQ_INT(0x5A, FIRE_STATE_NORMAL);
    ASSERT_EQ_INT(0xA5, FIRE_STATE_ALARM);
    ASSERT_EQ_INT(0x3C, FIRE_STATE_FAULT);

    const fire_sensor_input_t normal_in = {500U, 930U, true};

    /* Corrupted state during process_sample must recover safely to FAULT */
    ctx.state        = (fire_alarm_state_t)0xFFU;
    ctx.alarm_streak = 2U;
    ASSERT_EQ_INT(FIRE_STATE_FAULT, fire_alarm_process_sample(&ctx, &normal_in));
    ASSERT_EQ_INT(FIRE_STATE_FAULT, ctx.state);
    ASSERT_EQ_INT(0, ctx.alarm_streak);
    ASSERT_TRUE(!ctx.outputs.alarm_led_on);
    ASSERT_TRUE(!ctx.outputs.buzzer_on);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    /* Subsequent normal sample returns cleanly to NORMAL */
    ASSERT_EQ_INT(FIRE_STATE_NORMAL, fire_alarm_process_sample(&ctx, &normal_in));
    ASSERT_TRUE(!ctx.outputs.fault_led_on);

    /* Corrupted state during try_reset must also transition safely to FAULT */
    ctx.state = (fire_alarm_state_t)0x00U;
    ASSERT_EQ_INT(FIRE_RESET_NOT_IN_ALARM, fire_alarm_try_reset(&ctx, &normal_in));
    ASSERT_EQ_INT(FIRE_STATE_FAULT, ctx.state);
    ASSERT_TRUE(ctx.outputs.fault_led_on);

    return true;
}

static bool test_telemetry_truncation_and_subzero_edge_cases(void)
{
    fire_alarm_ctx_t ctx;
    char full_buf[TELEMETRY_BUF_SIZE];
    char small_buf[TELEMETRY_BUF_SIZE];

    fire_alarm_init(&ctx);

    /* Verify -9..-1 deci-Celsius values all preserve the '-' sign */
    const int16_t subzero_cases[] = {-9, -5, -1};
    const char *expected_tokens[] = {"TEMP: -0.9 C", "TEMP: -0.5 C", "TEMP: -0.1 C"};
    for (size_t i = 0U; i < (sizeof(subzero_cases) / sizeof(subzero_cases[0])); i++) {
        ctx.last_temp_deci_c = subzero_cases[i];
        int len = fire_alarm_format_telemetry(&ctx, 7U, full_buf, sizeof(full_buf));
        ASSERT_TRUE(len > 0);
        ASSERT_TRUE(strstr(full_buf, expected_tokens[i]) != NULL);
    }

    /* Exact buffer truncation boundary: exact_len fails (-1), exact_len + 1 succeeds */
    const fire_sensor_input_t sample = {500U, 620U, true};
    (void)fire_alarm_process_sample(&ctx, &sample);

    int exact_len = fire_alarm_format_telemetry(&ctx, 42U, full_buf, sizeof(full_buf));
    ASSERT_TRUE(exact_len > 0);
    ASSERT_EQ_INT((int)strlen(full_buf), exact_len);

    ASSERT_EQ_INT(-1, fire_alarm_format_telemetry(&ctx, 42U, small_buf, (size_t)exact_len));
    ASSERT_EQ_INT(-1, fire_alarm_format_telemetry(&ctx, 42U, small_buf, 1U));
    ASSERT_EQ_INT('\0', small_buf[0]);

    int fit_len = fire_alarm_format_telemetry(&ctx, 42U, small_buf, (size_t)exact_len + 1U);
    ASSERT_EQ_INT(exact_len, fit_len);
    ASSERT_EQ_INT(0, strcmp(full_buf, small_buf));

    /* Reset event string helper mapping */
    ASSERT_TRUE(fire_alarm_reset_event_to_str(FIRE_RESET_NOT_IN_ALARM) == NULL);
    ASSERT_TRUE(fire_alarm_reset_event_to_str(FIRE_RESET_REJECTED_CONDITION_ACTIVE) != NULL);
    ASSERT_TRUE(fire_alarm_reset_event_to_str(FIRE_RESET_CLEARED_TO_NORMAL) != NULL);
    ASSERT_TRUE(fire_alarm_reset_event_to_str(FIRE_RESET_CLEARED_TO_FAULT) != NULL);

    return true;
}

int main(void)
{
    (void)printf("=== Fire Alarm Unit Test Suite ===\n");

    RUN_TEST(test_initial_state);
    RUN_TEST(test_adc_conversions_and_thresholds);
    RUN_TEST(test_live_zero_boundary_values);
    RUN_TEST(test_false_alarm_rejection);
    RUN_TEST(test_exact_threshold_alarm_smoke_and_temp);
    RUN_TEST(test_latched_alarm_and_reset_behavior);
    RUN_TEST(test_sensor_disconnect_during_alarm);
    RUN_TEST(test_negative_temp_and_telemetry_formatting);
    RUN_TEST(test_single_sensor_fault_does_not_blind_healthy_sensor);
    RUN_TEST(test_fail_closed_reset_on_blindness_and_null);
    RUN_TEST(test_corrupted_state_recovery_to_fault);
    RUN_TEST(test_telemetry_truncation_and_subzero_edge_cases);

    (void)printf("\nSummary: %d/%d tests passed.\n",
                 g_tests_run - g_tests_failed,
                 g_tests_run);

    return (g_tests_failed == 0) ? 0 : 1;
}
