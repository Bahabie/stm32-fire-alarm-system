/*
 * Copyright (c) 2026 Ali Baha Yorgancioglu. All rights reserved.
 * License: Evaluation and portfolio review only. No commercial use without permission.
 */

#ifndef MAIN_H
#define MAIN_H

#ifndef SIMULATION_MODE
#include "stm32f4xx_hal.h"
#endif

#include "board_config.h"
#include "fire_alarm.h"

void Error_Handler(void);
#ifndef SIMULATION_MODE
void Fault_Trap(void);
#endif

#endif /* MAIN_H */
