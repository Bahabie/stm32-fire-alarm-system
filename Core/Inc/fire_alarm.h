/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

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

/**
 * @brief Initializes the fire alarm context to NORMAL state and updates outputs.
 * @param ctx Pointer to the context structure to initialize (no-op if NULL).
 */
void fire_alarm_init(fire_alarm_ctx_t *ctx);

/**
 * @brief Converts a 12-bit raw ADC count to millivolts, clamped to ADC_MAX_COUNTS.
 * @param adc_raw Raw ADC sample count.
 * @return Voltage in millivolts [0..ADC_VREF_MV].
 */
uint16_t fire_alarm_adc_to_mv(uint16_t adc_raw);

/**
 * @brief Converts a raw smoke-sensor ADC count to concentration in ppm.
 * @param adc_raw Raw ADC sample count from the smoke channel.
 * @return Smoke concentration in ppm [0..SMOKE_MAX_PPM].
 */
uint16_t fire_alarm_adc_to_smoke_ppm(uint16_t adc_raw);

/**
 * @brief Converts a raw TMP36 ADC count to fixed-point temperature in deci-Celsius.
 * @param adc_raw Raw ADC sample count from the temperature channel.
 * @return Temperature in 0.1 C units (e.g., 249 represents 24.9 C).
 */
int16_t  fire_alarm_adc_to_temp_deci_c(uint16_t adc_raw);

/**
 * @brief Evaluates ADC status and live-zero bounds to build the active fault bitmask.
 * @param input Pointer to the sensor snapshot to validate.
 * @return Bitmask of FAULT_* flags (FAULT_NONE if all checks pass).
 */
uint8_t  fire_alarm_detect_faults(const fire_sensor_input_t *input);

/**
 * @brief Processes one periodic sensor sample and advances the fire alarm FSM.
 * @param ctx Pointer to the fire alarm context.
 * @param input Pointer to the newly acquired sensor snapshot.
 * @return Resulting FSM state (FIRE_STATE_FAULT if ctx is NULL).
 */
fire_alarm_state_t  fire_alarm_process_sample(fire_alarm_ctx_t *ctx,
                                              const fire_sensor_input_t *input);

/**
 * @brief Attempts a fail-closed reset from latched ALARM using a fresh sensor snapshot.
 * @param ctx Pointer to the fire alarm context.
 * @param current_input Pointer to the current sensor snapshot used to verify clearance.
 * @return Reset outcome indicating clearance to NORMAL/FAULT, rejection, or non-alarm state.
 */
fire_reset_result_t fire_alarm_try_reset(fire_alarm_ctx_t *ctx,
                                         const fire_sensor_input_t *current_input);

/**
 * @brief Returns the static uppercase label for a fire alarm FSM state.
 * @param state FSM state value.
 * @return Static string ("NORMAL", "ALARM", "FAULT", or "UNKNOWN").
 */
const char *fire_alarm_state_to_str(fire_alarm_state_t state);

/**
 * @brief Returns the static log message corresponding to a reset attempt result.
 * @param res Reset result code from fire_alarm_try_reset().
 * @return Static event message string, or NULL for FIRE_RESET_NOT_IN_ALARM.
 */
const char *fire_alarm_reset_event_to_str(fire_reset_result_t res);

/**
 * @brief Formats a bounded, null-terminated telemetry line without stdio.
 * @param ctx Pointer to the fire alarm context.
 * @param elapsed_sec Elapsed uptime in seconds.
 * @param buf Destination character buffer.
 * @param buf_size Size of destination buffer in bytes.
 * @return Number of characters written excluding NUL, or -1 on error/truncation.
 */
int fire_alarm_format_telemetry(const fire_alarm_ctx_t *ctx,
                                uint32_t elapsed_sec,
                                char *buf,
                                size_t buf_size);

#endif /* FIRE_ALARM_H */
