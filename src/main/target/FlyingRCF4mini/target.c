/*
 * This file is part of Cleanflight and Betaflight.
 *
 * Cleanflight and Betaflight are free software. You can redistribute
 * this software and/or modify this software under the terms of the
 * GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Cleanflight and Betaflight are distributed in the hope that they
 * will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software.
 *
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdint.h>

#include "platform.h"
#include "drivers/io.h"

#include "drivers/dma.h"
#include "drivers/timer.h"
#include "drivers/timer_def.h"

const timerHardware_t timerHardware[USABLE_TIMER_CHANNEL_COUNT] = {
    DEF_TIM(TIM8,  CH4,  PC9,  TIM_USE_MOTOR, 0, 0), // MOTOR1 - S1 (main motor)       DMA2_ST7_CH7
    DEF_TIM(TIM8,  CH3,  PC8,  TIM_USE_MOTOR, 0, 0), // MOTOR2 - S2 (tail motor)        DMA2_ST2_CH0

    DEF_TIM(TIM1,  CH3N, PB15, TIM_USE_SERVO, 0, 0), // SERVO1 - S3                     DMA2_ST6_CH0
    DEF_TIM(TIM1,  CH1,  PA8,  TIM_USE_SERVO, 0, 2), // SERVO2 - S4                     DMA2_ST3_CH6
    DEF_TIM(TIM2,  CH4,  PB11, TIM_USE_SERVO, 0, 0), // SERVO3 - S5                     DMA1_ST7_CH3
    DEF_TIM(TIM2,  CH3,  PB10, TIM_USE_SERVO, 0, 0), // SERVO4 - S6 (tail servo)        DMA1_ST1_CH3

    DEF_TIM(TIM3,  CH4,  PB1,  TIM_USE_LED,   0, 0), // LED_STRIP - LED pad (WS2812)    DMA1_ST2_CH5
};
