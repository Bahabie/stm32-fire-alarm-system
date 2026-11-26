/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

/* System clock and TIM2 1 Hz configuration (STM32F407 / STM32F446) */
#define SYSCLK_FREQ_HZ              (84000000UL)
#define APB1_TIMER_CLK_HZ           (84000000UL)
#define TIM2_PRESCALER              (8399U)
#define TIM2_PERIOD                 (9999U)

/* 12-bit ADC parameters and live-zero fault bounds */
#define ADC_MAX_COUNTS              (4095U)
#define ADC_VREF_MV                 (3300U)
#define ADC_FAULT_LOW_THRESHOLD     (200U)  /* ~161 mV: open wire / GND short */
#define ADC_FAULT_HIGH_THRESHOLD    (3900U) /* ~3143 mV: VCC short */
#define ADC_POLL_TIMEOUT_MS         (10U)

/* Smoke sensor linear scaling: 200 mV -> 0 ppm, 3000 mV -> 1000 ppm */
#define SMOKE_MIN_MV                (200U)
#define SMOKE_MAX_MV                (3000U)
#define SMOKE_MAX_PPM               (1000U)
#define SMOKE_ALARM_THRESHOLD_PPM   (300U)

/* TMP36 temperature sensor: 500 mV offset, 10 mV/C (1 mV = 0.1 C) */
#define TEMP_OFFSET_MV              (500)
#define TEMP_ALARM_THRESHOLD_DECI_C (550)   /* 55.0 C in deci-Celsius */

/* Alarm persistence, reset debounce, and UART parameters */
#define ALARM_CONFIRM_COUNT         (3U)
#define RESET_DEBOUNCE_MS           (50U)
#define UART_BAUDRATE               (115200U)
#define UART_TX_TIMEOUT_MS          (50U)
#define TELEMETRY_BUF_SIZE          (160U)

/* Pin mapping (STM32F407 / STM32F446) */
#define SMOKE_ADC_GPIO_Port         GPIOA
#define SMOKE_ADC_Pin               GPIO_PIN_0
#define SMOKE_ADC_CHANNEL           ADC_CHANNEL_0

#define TEMP_ADC_GPIO_Port          GPIOA
#define TEMP_ADC_Pin                GPIO_PIN_1
#define TEMP_ADC_CHANNEL            ADC_CHANNEL_1

#define USART2_TX_GPIO_Port         GPIOA
#define USART2_TX_Pin               GPIO_PIN_2
/* PA3 (USART2_RX) intentionally unused: USART2 operates in TX-only mode. */

#define ALARM_LED_GPIO_Port         GPIOB
#define ALARM_LED_Pin               GPIO_PIN_0

#define BUZZER_GPIO_Port            GPIOB
#define BUZZER_Pin                  GPIO_PIN_1

#define FAULT_LED_GPIO_Port         GPIOB
#define FAULT_LED_Pin               GPIO_PIN_2

#define RESET_BTN_GPIO_Port         GPIOC
#define RESET_BTN_Pin               GPIO_PIN_13
#define RESET_BTN_EXTI_IRQn         EXTI15_10_IRQn

#endif /* BOARD_CONFIG_H */
