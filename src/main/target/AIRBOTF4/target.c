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
    DEF_TIM(TIM12, CH1,  PB14, TIM_USE_PPM,      0, 0),   // PPM / PWM1  (B14 AF9)
    DEF_TIM(TIM12, CH2,  PB15, TIM_USE_PWM,      0, 0),   // PWM2         (B15 AF9)
    DEF_TIM(TIM8,  CH1,  PC6,  TIM_USE_PWM,      0, 0),   // PWM3         (C06 AF3)
    DEF_TIM(TIM8,  CH2,  PC7,  TIM_USE_PWM,      0, 0),   // PWM4         (C07 AF3)
    DEF_TIM(TIM8,  CH3,  PC8,  TIM_USE_PWM,      0, 0),   // PWM5         (C08 AF3)
    DEF_TIM(TIM8,  CH4,  PC9,  TIM_USE_PWM,      0, 0),   // PWM6         (C09 AF3)
    DEF_TIM(TIM3,  CH3,  PB0,  TIM_USE_MOTOR,    0, 0),   // MOTOR 1      (B00 AF2)
    DEF_TIM(TIM3,  CH4,  PB1,  TIM_USE_MOTOR,    0, 0),   // MOTOR 2      (B01 AF2)
    DEF_TIM(TIM2,  CH4,  PA3,  TIM_USE_MOTOR,    0, 0),   // MOTOR 3      (A03 AF1)
    DEF_TIM(TIM2,  CH3,  PA2,  TIM_USE_MOTOR,    0, 0),   // MOTOR 4      (A02 AF1)
    DEF_TIM(TIM5,  CH2,  PA1,  TIM_USE_MOTOR,    0, 0),   // MOTOR 5      (A01 AF2)
    DEF_TIM(TIM1,  CH1,  PA8,  TIM_USE_MOTOR,    0, 0),   // MOTOR 6      (A08 AF1)
    DEF_TIM(TIM4,  CH1,  PB6,  TIM_USE_LED,      0, 0),   // LED strip    (B06 AF2)
};
