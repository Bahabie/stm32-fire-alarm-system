#ifndef FIRE_ALARM_H
#define FIRE_ALARM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Fault source bitmask flags */
#define FAULT_NONE          (0x00U)
#define FAULT_SMOKE_SENSOR  (1U << 0)
#define FAULT_TEMP_SENSOR   (1U << 1)
#define FAULT_ADC_READ      (1U << 2)

typedef enum {
    FIRE_STATE_NORMAL = 0x5AU,
    FIRE_STATE_ALARM  = 0xA5U,
    FIRE_STATE_FAULT  = 0x3CU
} fire_alarm_state_t;

typedef enum {
    FIRE_RESET_NOT_IN_ALARM = 0,
    FIRE_RESET_REJECTED_CONDITION_ACTIVE,
    FIRE_RESET_CLEARED_TO_NORMAL,
    FIRE_RESET_CLEARED_TO_FAULT
} fire_reset_result_t;

typedef struct {
    uint16_t smoke_adc;
    uint16_t temp_adc;
    bool     adc_read_ok;
} fire_sensor_input_t;

typedef struct {
    bool alarm_led_on;
    bool buzzer_on;
    bool fault_led_on;
} fire_outputs_t;

typedef struct {
    fire_alarm_state_t state;
    uint8_t            alarm_streak;
    uint8_t            fault_mask;
    uint16_t           last_smoke_adc;
    uint16_t           last_temp_adc;
    uint16_t           last_smoke_ppm;
    int16_t            last_temp_deci_c;
    bool               last_adc_ok;
    fire_outputs_t     outputs;
} fire_alarm_ctx_t;

void fire_alarm_init(fire_alarm_ctx_t *ctx);

uint16_t fire_alarm_adc_to_mv(uint16_t adc_raw);
uint16_t fire_alarm_adc_to_smoke_ppm(uint16_t adc_raw);
int16_t  fire_alarm_adc_to_temp_deci_c(uint16_t adc_raw);
uint8_t  fire_alarm_detect_faults(const fire_sensor_input_t *input);

fire_alarm_state_t  fire_alarm_process_sample(fire_alarm_ctx_t *ctx,
                                              const fire_sensor_input_t *input);
fire_reset_result_t fire_alarm_try_reset(fire_alarm_ctx_t *ctx,
                                         const fire_sensor_input_t *current_input);

const char *fire_alarm_state_to_str(fire_alarm_state_t state);
const char *fire_alarm_reset_event_to_str(fire_reset_result_t res);
int fire_alarm_format_telemetry(const fire_alarm_ctx_t *ctx,
                                uint32_t elapsed_sec,
                                char *buf,
                                size_t buf_size);

#endif /* FIRE_ALARM_H */
