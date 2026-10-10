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
    DEF_TIM(TIM9,  CH2,  PA3,  TIM_USE_PPM,   0, 0), // PPM 1 - A03 (RX2 SBUS pad)
    DEF_TIM(TIM8,  CH4,  PC9,  TIM_USE_MOTOR, 0, 0), // MOTOR 1 - C09
    DEF_TIM(TIM2,  CH3,  PB10, TIM_USE_SERVO, 0, 0), // SERVO 1 - B10
    DEF_TIM(TIM2,  CH4,  PB11, TIM_USE_SERVO, 0, 0), // SERVO 2 - B11
    DEF_TIM(TIM1,  CH1,  PA8,  TIM_USE_SERVO, 0, 0), // SERVO 3 - A08
    DEF_TIM(TIM1,  CH3N, PB15, TIM_USE_SERVO, 0, 1), // SERVO 4 - B15
    DEF_TIM(TIM3,  CH4,  PB1,  TIM_USE_LED,   0, 0), // LED_STRIP 1 - B01 (LED pad S12/PWM12; DMA1 Stream2, frees DMA1 Stream4 for SPI2_MOSI/SD card)
    DEF_TIM(TIM11, CH1,  PB9,  TIM_USE_BEEPER, 0, 0), // BEEPER 1 - B09
};
