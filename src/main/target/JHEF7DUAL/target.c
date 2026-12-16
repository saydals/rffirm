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
    DEF_TIM(TIM9,  CH2,  PA3,  TIM_USE_PPM,   0, 0), // PPM 1 - A03 (PPM input)
    DEF_TIM(TIM3,  CH3,  PB0,  TIM_USE_SERVO, 0, 0), // SERVO 1 - B00
    DEF_TIM(TIM3,  CH4,  PB1,  TIM_USE_SERVO, 0, 0), // SERVO 2 - B01
    DEF_TIM(TIM3,  CH1,  PB4,  TIM_USE_SERVO, 0, 0), // SERVO 3 - B04
    DEF_TIM(TIM2,  CH2,  PB3,  TIM_USE_FREQ,  0, 0), // FREQ 1 - B03
    DEF_TIM(TIM8,  CH4,  PC9,  TIM_USE_ANY,   0, 0), // spare - C09
    DEF_TIM(TIM8,  CH3,  PC8,  TIM_USE_ANY,   0, 0), // spare - C08
    DEF_TIM(TIM1,  CH1,  PA8,  TIM_USE_LED,   0, 0), // LED_STRIP 1 - A08 (LED strip)
    DEF_TIM(TIM4,  CH3,  PB8,  TIM_USE_CAMERA_CONTROL, 0, 0), // CAMERA_CONTROL 1 - B08
    DEF_TIM(TIM3,  CH2,  PC7,  TIM_USE_SERVO, 0, 0), // SERVO 4 - C07
    DEF_TIM(TIM5,  CH2,  PA1,  TIM_USE_MOTOR, 0, 0), // MOTOR 1 - A01
    DEF_TIM(TIM1,  CH3,  PA10, TIM_USE_ANY,   0, 0), // spare - A10
};
