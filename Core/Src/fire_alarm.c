/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "fire_alarm.h"
#include "board_config.h"

_Static_assert(ADC_FAULT_LOW_THRESHOLD < ADC_FAULT_HIGH_THRESHOLD,
               "Invalid live-zero ADC bounds");
_Static_assert(ADC_FAULT_HIGH_THRESHOLD <= ADC_MAX_COUNTS,
               "ADC_FAULT_HIGH_THRESHOLD exceeds 12-bit max");
_Static_assert(SMOKE_MAX_MV > SMOKE_MIN_MV,
               "SMOKE_MAX_MV must exceed SMOKE_MIN_MV");
_Static_assert(TELEMETRY_BUF_SIZE >= 120U,
               "TELEMETRY_BUF_SIZE too small for telemetry frame");
_Static_assert((APB1_TIMER_CLK_HZ / ((uint32_t)(TIM2_PRESCALER + 1U) *
                                     (uint32_t)(TIM2_PERIOD + 1U))) == 1UL,
               "TIM2 prescaler/period must produce 1 Hz update rate");
_Static_assert((APB1_TIMER_CLK_HZ % ((uint32_t)(TIM2_PRESCALER + 1U) *
                                     (uint32_t)(TIM2_PERIOD + 1U))) == 0UL,
               "TIM2 1 Hz clock division must be exact");

static bool fire_alarm_state_is_valid(fire_alarm_state_t state)
{
    return (state == FIRE_STATE_NORMAL) ||
           (state == FIRE_STATE_ALARM)  ||
           (state == FIRE_STATE_FAULT);
}

static bool fire_alarm_all_sensors_faulted(const fire_alarm_ctx_t *ctx)
{
    return (!ctx->last_adc_ok) ||
           ((ctx->fault_mask & (FAULT_SMOKE_SENSOR | FAULT_TEMP_SENSOR)) ==
            (FAULT_SMOKE_SENSOR | FAULT_TEMP_SENSOR));
}

static void fire_alarm_update_outputs(fire_alarm_ctx_t *ctx)
{
    bool state_valid  = fire_alarm_state_is_valid(ctx->state);
    bool alarm_active = (ctx->state == FIRE_STATE_ALARM);
    bool fault_active = (!state_valid) ||
                        (ctx->state == FIRE_STATE_FAULT) ||
                        (ctx->fault_mask != FAULT_NONE);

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

    *ctx             = (fire_alarm_ctx_t){0};
    ctx->state       = FIRE_STATE_NORMAL;
    ctx->last_adc_ok = true;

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

    bool state_corrupted = !fire_alarm_state_is_valid(ctx->state);
    if (state_corrupted) {
        ctx->state        = FIRE_STATE_FAULT;
        ctx->alarm_streak = 0U;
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

    /*
     * Only suspend fire detection when all sensor inputs are unavailable.
     * A single-sensor fault must not blind the remaining healthy sensor.
     */
    if (fire_alarm_all_sensors_faulted(ctx)) {
        ctx->state        = FIRE_STATE_FAULT;
        ctx->alarm_streak = 0U;
        fire_alarm_update_outputs(ctx);
        return ctx->state;
    }

    if (fire_alarm_threshold_exceeded(ctx)) {
        if (ctx->alarm_streak < ALARM_CONFIRM_COUNT) {
            ctx->alarm_streak++;
        }
        if (ctx->alarm_streak >= ALARM_CONFIRM_COUNT) {
            ctx->state = FIRE_STATE_ALARM;
            fire_alarm_update_outputs(ctx);
            return ctx->state;
        }
    } else {
        ctx->alarm_streak = 0U;
    }

    ctx->state = (state_corrupted || (ctx->fault_mask != FAULT_NONE))
                     ? FIRE_STATE_FAULT
                     : FIRE_STATE_NORMAL;
    fire_alarm_update_outputs(ctx);
    return ctx->state;
}

fire_reset_result_t fire_alarm_try_reset(fire_alarm_ctx_t *ctx,
                                         const fire_sensor_input_t *current_input)
{
    if (ctx == NULL) {
        return FIRE_RESET_NOT_IN_ALARM;
    }

    if (!fire_alarm_state_is_valid(ctx->state)) {
        ctx->state        = FIRE_STATE_FAULT;
        ctx->alarm_streak = 0U;
        fire_alarm_update_outputs(ctx);
        return FIRE_RESET_NOT_IN_ALARM;
    }

    if (ctx->state != FIRE_STATE_ALARM) {
        return FIRE_RESET_NOT_IN_ALARM;
    }

    /* Fail closed when no fresh sensor snapshot is provided. */
    if (current_input == NULL) {
        ctx->alarm_streak = ALARM_CONFIRM_COUNT;
        fire_alarm_update_outputs(ctx);
        return FIRE_RESET_REJECTED_CONDITION_ACTIVE;
    }

    fire_alarm_store_sample(ctx, current_input);

    /* Fail closed when total sensor blindness or active fire condition exists. */
    if (fire_alarm_all_sensors_faulted(ctx) || fire_alarm_threshold_exceeded(ctx)) {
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

const char *fire_alarm_reset_event_to_str(fire_reset_result_t res)
{
    switch (res) {
        case FIRE_RESET_REJECTED_CONDITION_ACTIVE:
            return "[EVENT] Reset reddedildi: Alarm kosullari devam ediyor.";
        case FIRE_RESET_CLEARED_TO_NORMAL:
            return "[EVENT] Reset basarili: Sistem NORMAL durumuna dondu.";
        case FIRE_RESET_CLEARED_TO_FAULT:
            return "[EVENT] Reset sonrasi sensor arizasi tespit edildi: "
                   "Sistem FAULT durumuna gecti.";
        case FIRE_RESET_NOT_IN_ALARM:
        default:
            return NULL;
    }
}

typedef struct {
    char  *buf;
    size_t cap;
    size_t pos;
    bool   ok;
} fmt_writer_t;

static void fmt_put_char(fmt_writer_t *w, char c)
{
    if (!w->ok) {
        return;
    }
    if ((w->pos + 1U) >= w->cap) {
        w->ok = false;
        return;
    }
    w->buf[w->pos++] = c;
}

static void fmt_put_str(fmt_writer_t *w, const char *s)
{
    while ((*s != '\0') && w->ok) {
        fmt_put_char(w, *s++);
    }
}

static void fmt_put_str_left(fmt_writer_t *w, const char *s, size_t min_width)
{
    size_t len = 0U;
    while (s[len] != '\0') {
        fmt_put_char(w, s[len]);
        len++;
    }
    while (len < min_width) {
        fmt_put_char(w, ' ');
        len++;
    }
}

static void fmt_put_uint(fmt_writer_t *w,
                         uint32_t val,
                         size_t min_width,
                         char pad_char)
{
    char digits[10];
    size_t count = 0U;

    do {
        digits[count++] = (char)('0' + (val % 10U));
        val /= 10U;
    } while (val != 0U);

    while (count < min_width) {
        fmt_put_char(w, pad_char);
        min_width--;
    }

    while (count > 0U) {
        fmt_put_char(w, digits[--count]);
    }
}

static void fmt_put_hex_u8(fmt_writer_t *w, uint8_t val)
{
    static const char hex_digits[16] = "0123456789ABCDEF";
    fmt_put_char(w, hex_digits[(val >> 4U) & 0x0FU]);
    fmt_put_char(w, hex_digits[val & 0x0FU]);
}

static void fmt_put_temp_deci_c(fmt_writer_t *w, int16_t temp_deci_c, size_t min_width)
{
    char tmp[12];
    fmt_writer_t tw = {tmp, sizeof(tmp), 0U, true};

    /* Compute sign before division so values in -9..-1 keep their '-' sign. */
    bool is_neg       = (temp_deci_c < 0);
    uint32_t abs_temp = is_neg ? (uint32_t)(-(int32_t)temp_deci_c)
                               : (uint32_t)temp_deci_c;

    if (is_neg) {
        fmt_put_char(&tw, '-');
    }
    fmt_put_uint(&tw, abs_temp / 10U, 1U, '0');
    fmt_put_char(&tw, '.');
    fmt_put_char(&tw, (char)('0' + (abs_temp % 10U)));

    if (!tw.ok) {
        w->ok = false;
        return;
    }
    tmp[tw.pos] = '\0';

    for (size_t pad = tw.pos; pad < min_width; pad++) {
        fmt_put_char(w, ' ');
    }
    fmt_put_str(w, tmp);
}

int fire_alarm_format_telemetry(const fire_alarm_ctx_t *ctx,
                                uint32_t elapsed_sec,
                                char *buf,
                                size_t buf_size)
{
    if ((ctx == NULL) || (buf == NULL) || (buf_size == 0U)) {
        return -1;
    }

    fmt_writer_t w = {buf, buf_size, 0U, true};

    fmt_put_str(&w, "[t=");
    fmt_put_uint(&w, elapsed_sec, 4U, '0');
    fmt_put_str(&w, "s] STATE:");
    fmt_put_str_left(&w, fire_alarm_state_to_str(ctx->state), 6U);
    fmt_put_str(&w, " | SMOKE:");
    fmt_put_uint(&w, (uint32_t)ctx->last_smoke_ppm, 4U, ' ');
    fmt_put_str(&w, " ppm (ADC:");
    fmt_put_uint(&w, (uint32_t)ctx->last_smoke_adc, 4U, ' ');
    fmt_put_str(&w, ") | TEMP:");
    fmt_put_temp_deci_c(&w, ctx->last_temp_deci_c, 5U);
    fmt_put_str(&w, " C (ADC:");
    fmt_put_uint(&w, (uint32_t)ctx->last_temp_adc, 4U, ' ');
    fmt_put_str(&w, ") | STREAK:");
    fmt_put_uint(&w, (uint32_t)ctx->alarm_streak, 1U, '0');
    fmt_put_char(&w, '/');
    fmt_put_uint(&w, (uint32_t)ALARM_CONFIRM_COUNT, 1U, '0');
    fmt_put_str(&w, " | FAULT:0x");
    fmt_put_hex_u8(&w, ctx->fault_mask);

    buf[w.pos] = '\0';
    return w.ok ? (int)w.pos : -1;
}
