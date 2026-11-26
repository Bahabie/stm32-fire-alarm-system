/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#include "board_config.h"
#include "fire_alarm.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint16_t smoke_adc;
    uint16_t temp_adc;
    bool     adc_read_ok;
    bool     press_reset_after_tick;
} sim_step_t;

static void print_telemetry_line(const fire_alarm_ctx_t *ctx,
                                 uint32_t elapsed_sec,
                                 char *buf,
                                 size_t buf_size)
{
    if (fire_alarm_format_telemetry(ctx, elapsed_sec, buf, buf_size) > 0) {
        (void)printf("%s | OUT[LED:%u BUZ:%u FLT:%u]\n",
                     buf,
                     ctx->outputs.alarm_led_on ? 1U : 0U,
                     ctx->outputs.buzzer_on ? 1U : 0U,
                     ctx->outputs.fault_led_on ? 1U : 0U);
    }
}

int main(void)
{
    static const sim_step_t scenario[13] = {
        {500U,  930U,  true, false}, /* Baslangic: Normal calisma */
        {1400U, 940U,  true, false}, /* Anlik duman yukselmesi (1/3) */
        {1450U, 950U,  true, false}, /* Anlik duman yukselmesi (2/3) */
        {520U,  930U,  true, false}, /* Normal olcum: 2 adimlik yanlis alarm reddedildi */
        {50U,   930U,  true, false}, /* Duman sensoru kablo kopuklugu (<200 ADC) */
        {50U,   4000U, true, false}, /* Sicaklik sensoru VCC kisa devresi (>3900 ADC) */
        {500U,  930U,  true, false}, /* Sensorler duzeldi: Sistem NORMAL durumuna dondu */
        {1550U, 1350U, true, false}, /* Gercek yangin baslangici (1/3) */
        {1650U, 1410U, true, false}, /* Yangin devam ediyor (2/3) */
        {1750U, 1470U, true, false}, /* Yangin dogrulandi (3/3): ALARM aktif ve kilitli */
        {1700U, 1450U, true, true},  /* Yangin surerken reset butonu denemesi */
        {480U,  930U,  true, false}, /* Degerler normale dondu: Alarm kilitli kalir */
        {480U,  930U,  true, true}   /* Yangin bittikten sonra reset butonu denemesi */
    };

    fire_alarm_ctx_t ctx;
    char telemetry_buf[TELEMETRY_BUF_SIZE];

    fire_alarm_init(&ctx);

    (void)printf("=== STM32 Yangin Algilama ve Alarm Kontrol Sistemi Simulasyonu ===\n");
    (void)printf("Esikler: Duman >= %u ppm | Sicaklik >= %d.%d C | Onay: %u olcum\n",
                 (unsigned int)SMOKE_ALARM_THRESHOLD_PPM,
                 TEMP_ALARM_THRESHOLD_DECI_C / 10,
                 TEMP_ALARM_THRESHOLD_DECI_C % 10,
                 (unsigned int)ALARM_CONFIRM_COUNT);
    (void)printf("Live-Zero Sinirlari: ADC [%u .. %u]\n\n",
                 (unsigned int)ADC_FAULT_LOW_THRESHOLD,
                 (unsigned int)ADC_FAULT_HIGH_THRESHOLD);

    const size_t total_steps = sizeof(scenario) / sizeof(scenario[0]);

    for (size_t i = 0U; i < total_steps; i++) {
        const sim_step_t *step    = &scenario[i];
        fire_sensor_input_t input = {
            .smoke_adc   = step->smoke_adc,
            .temp_adc    = step->temp_adc,
            .adc_read_ok = step->adc_read_ok
        };

        (void)fire_alarm_process_sample(&ctx, &input);
        print_telemetry_line(&ctx, (uint32_t)i, telemetry_buf, sizeof(telemetry_buf));

        if (step->press_reset_after_tick) {
            fire_reset_result_t res = fire_alarm_try_reset(&ctx, &input);
            const char *event_msg   = fire_alarm_reset_event_to_str(res);
            if (event_msg != NULL) {
                (void)printf("%s\n", event_msg);
            }
            if (res == FIRE_RESET_CLEARED_TO_NORMAL) {
                print_telemetry_line(&ctx,
                                     (uint32_t)i,
                                     telemetry_buf,
                                     sizeof(telemetry_buf));
            }
        }
    }

    (void)printf("\n=== Simulasyon tamamlandi (%zu adim) ===\n", total_steps);
    return 0;
}
