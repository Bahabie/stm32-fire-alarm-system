#include "fire_alarm.h"
#include "board_config.h"

#include <stdio.h>

static void fire_alarm_update_outputs(fire_alarm_ctx_t *ctx)
{
    bool alarm_active = (ctx->state == FIRE_STATE_ALARM);
    bool fault_active = (ctx->state == FIRE_STATE_FAULT) || (ctx->fault_mask != FAULT_NONE);

    ctx->outputs.alarm_led_on = alarm_active;
    ctx->outputs.buzzer_on    = alarm_active;
    ctx->outputs.fault_led_on = fault_active;
}

static void fire_alarm_store_sample(fire_alarm_ctx_t *ctx,
                                    const fire_sensor_input_t *input)
{
    ctx->last_adc_ok = input->adc_read_ok;
    ctx->fault_mask  = fire_alarm_detect_faults(input);

    if (!input->adc_read_ok) {
        ctx->last_smoke_adc   = 0U;
        ctx->last_temp_adc    = 0U;
        ctx->last_smoke_ppm   = 0U;
        ctx->last_temp_deci_c = 0;
        return;
    }

    ctx->last_smoke_adc   = input->smoke_adc;
    ctx->last_temp_adc    = input->temp_adc;
    ctx->last_smoke_ppm   = fire_alarm_adc_to_smoke_ppm(input->smoke_adc);
    ctx->last_temp_deci_c = fire_alarm_adc_to_temp_deci_c(input->temp_adc);
}

static bool fire_alarm_threshold_exceeded(const fire_alarm_ctx_t *ctx)
{
    if (!ctx->last_adc_ok) {
        return false;
    }

    bool smoke_valid = ((ctx->fault_mask & FAULT_SMOKE_SENSOR) == 0U);
    bool temp_valid  = ((ctx->fault_mask & FAULT_TEMP_SENSOR) == 0U);

    bool smoke_alarm = smoke_valid && (ctx->last_smoke_ppm >= SMOKE_ALARM_THRESHOLD_PPM);
    bool temp_alarm  = temp_valid  && (ctx->last_temp_deci_c >= TEMP_ALARM_THRESHOLD_DECI_C);

    return smoke_alarm || temp_alarm;
}

void fire_alarm_init(fire_alarm_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }

    ctx->state            = FIRE_STATE_NORMAL;
    ctx->alarm_streak     = 0U;
    ctx->fault_mask       = FAULT_NONE;
    ctx->last_smoke_adc   = 0U;
    ctx->last_temp_adc    = 0U;
    ctx->last_smoke_ppm   = 0U;
    ctx->last_temp_deci_c = 0;
    ctx->last_adc_ok      = true;

    fire_alarm_update_outputs(ctx);
}

uint16_t fire_alarm_adc_to_mv(uint16_t adc_raw)
{
    uint32_t clamped = (adc_raw > ADC_MAX_COUNTS) ? ADC_MAX_COUNTS : adc_raw;
    return (uint16_t)((clamped * (uint32_t)ADC_VREF_MV) / (uint32_t)ADC_MAX_COUNTS);
}

uint16_t fire_alarm_adc_to_smoke_ppm(uint16_t adc_raw)
{
    uint16_t mv = fire_alarm_adc_to_mv(adc_raw);

    if (mv <= SMOKE_MIN_MV) {
        return 0U;
    }
    if (mv >= SMOKE_MAX_MV) {
        return SMOKE_MAX_PPM;
    }

    uint32_t span_mv = (uint32_t)(SMOKE_MAX_MV - SMOKE_MIN_MV);
    uint32_t num     = (uint32_t)(mv - SMOKE_MIN_MV) * (uint32_t)SMOKE_MAX_PPM;
    return (uint16_t)(num / span_mv);
}

int16_t fire_alarm_adc_to_temp_deci_c(uint16_t adc_raw)
{
    /* TMP36: 10 mV/C with 500 mV offset => 1 mV corresponds directly to 0.1 C. */
    int32_t mv = (int32_t)fire_alarm_adc_to_mv(adc_raw);
    return (int16_t)(mv - TEMP_OFFSET_MV);
}

uint8_t fire_alarm_detect_faults(const fire_sensor_input_t *input)
{
    uint8_t mask = FAULT_NONE;

    if (input == NULL) {
        return FAULT_ADC_READ;
    }

    if (!input->adc_read_ok) {
        return FAULT_ADC_READ;
    }

    if ((input->smoke_adc < ADC_FAULT_LOW_THRESHOLD) ||
        (input->smoke_adc > ADC_FAULT_HIGH_THRESHOLD)) {
        mask |= FAULT_SMOKE_SENSOR;
    }

    if ((input->temp_adc < ADC_FAULT_LOW_THRESHOLD) ||
        (input->temp_adc > ADC_FAULT_HIGH_THRESHOLD)) {
        mask |= FAULT_TEMP_SENSOR;
    }

    return mask;
}

fire_alarm_state_t fire_alarm_process_sample(fire_alarm_ctx_t *ctx,
                                             const fire_sensor_input_t *input)
{
    if (ctx == NULL) {
        return FIRE_STATE_FAULT;
    }

    if (input == NULL) {
        fire_sensor_input_t failed_input = {0U, 0U, false};
        fire_alarm_store_sample(ctx, &failed_input);
    } else {
        fire_alarm_store_sample(ctx, input);
    }

    /*
     * Latched ALARM has priority over FAULT: a fire damaging a sensor cable
     * must not silence the alarm. The fault mask and fault LED still update
     * so operators see the sensor loss immediately.
     */
    if (ctx->state == FIRE_STATE_ALARM) {
        fire_alarm_update_outputs(ctx);
        return ctx->state;
    }

    if (ctx->fault_mask != FAULT_NONE) {
        ctx->state        = FIRE_STATE_FAULT;
        ctx->alarm_streak = 0U;
        fire_alarm_update_outputs(ctx);
        return ctx->state;
    }

    if (ctx->state == FIRE_STATE_FAULT) {
        ctx->state = FIRE_STATE_NORMAL;
    }

    if (fire_alarm_threshold_exceeded(ctx)) {
        if (ctx->alarm_streak < ALARM_CONFIRM_COUNT) {
            ctx->alarm_streak++;
        }
        if (ctx->alarm_streak >= ALARM_CONFIRM_COUNT) {
            ctx->state = FIRE_STATE_ALARM;
        }
    } else {
        ctx->alarm_streak = 0U;
    }

    fire_alarm_update_outputs(ctx);
    return ctx->state;
}

fire_reset_result_t fire_alarm_try_reset(fire_alarm_ctx_t *ctx,
                                         const fire_sensor_input_t *current_input)
{
    if (ctx == NULL) {
        return FIRE_RESET_NOT_IN_ALARM;
    }

    if (ctx->state != FIRE_STATE_ALARM) {
        return FIRE_RESET_NOT_IN_ALARM;
    }

    if (current_input != NULL) {
        fire_alarm_store_sample(ctx, current_input);
    }

    if (fire_alarm_threshold_exceeded(ctx)) {
        ctx->alarm_streak = ALARM_CONFIRM_COUNT;
        fire_alarm_update_outputs(ctx);
        return FIRE_RESET_REJECTED_CONDITION_ACTIVE;
    }

    ctx->alarm_streak = 0U;

    if (ctx->fault_mask != FAULT_NONE) {
        ctx->state = FIRE_STATE_FAULT;
        fire_alarm_update_outputs(ctx);
        return FIRE_RESET_CLEARED_TO_FAULT;
    }

    ctx->state = FIRE_STATE_NORMAL;
    fire_alarm_update_outputs(ctx);
    return FIRE_RESET_CLEARED_TO_NORMAL;
}

const char *fire_alarm_state_to_str(fire_alarm_state_t state)
{
    switch (state) {
        case FIRE_STATE_NORMAL:
            return "NORMAL";
        case FIRE_STATE_ALARM:
            return "ALARM";
        case FIRE_STATE_FAULT:
            return "FAULT";
        default:
            return "UNKNOWN";
    }
}

int fire_alarm_format_telemetry(const fire_alarm_ctx_t *ctx,
                                uint32_t elapsed_sec,
                                char *buf,
                                size_t buf_size)
{
    if ((ctx == NULL) || (buf == NULL) || (buf_size == 0U)) {
        return -1;
    }

    int32_t temp_val = (int32_t)ctx->last_temp_deci_c;
    const char *sign = (temp_val < 0) ? "-" : "";
    int32_t abs_temp = (temp_val < 0) ? -temp_val : temp_val;

    char temp_str[12];
    (void)snprintf(temp_str,
                   sizeof(temp_str),
                   "%s%ld.%ld",
                   sign,
                   (long)(abs_temp / 10),
                   (long)(abs_temp % 10));

    return snprintf(buf,
                    buf_size,
                    "[t=%04lus] STATE:%-6s | SMOKE:%4u ppm (ADC:%4u) | "
                    "TEMP:%5s C (ADC:%4u) | STREAK:%u/%u | FAULT:0x%02X",
                    (unsigned long)elapsed_sec,
                    fire_alarm_state_to_str(ctx->state),
                    (unsigned int)ctx->last_smoke_ppm,
                    (unsigned int)ctx->last_smoke_adc,
                    temp_str,
                    (unsigned int)ctx->last_temp_adc,
                    (unsigned int)ctx->alarm_streak,
                    (unsigned int)ALARM_CONFIRM_COUNT,
                    (unsigned int)ctx->fault_mask);
}
