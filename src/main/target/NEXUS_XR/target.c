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
    DEF_TIM(TIM1,  CH2, PA9,  TIM_USE_MOTOR, 0, 0), // MOTOR1

    DEF_TIM(TIM3,  CH1, PB4,  TIM_USE_SERVO, 0, 0), // SERVO1
    DEF_TIM(TIM3,  CH2, PB5,  TIM_USE_SERVO, 0, 0), // SERVO2
    DEF_TIM(TIM3,  CH3, PB0,  TIM_USE_SERVO, 0, 0), // SERVO3
    DEF_TIM(TIM2,  CH1, PA15, TIM_USE_SERVO, 0, 0), // SERVO4

    DEF_TIM(TIM5,  CH3, PA2,  TIM_USE_FREQ,  0, 0), // FREQ1 (RPM sensor)

    DEF_TIM(TIM11, CH1, PB9,  TIM_USE_ANY,   0, 0), // GYRO_CLK  (allocated by pin tag)

    // Spare timer pins from the config. Not assigned to any function by
    // default, but kept so they can be re-assigned from the CLI.
    DEF_TIM(TIM5,  CH1, PA0,  TIM_USE_ANY,   0, 0), // UART4 RX
    DEF_TIM(TIM5,  CH2, PA1,  TIM_USE_ANY,   0, 0), // UART4 TX
    DEF_TIM(TIM9,  CH2, PA3,  TIM_USE_ANY,   0, 0), // UART2 RX
    DEF_TIM(TIM3,  CH4, PB1,  TIM_USE_ANY,   0, 0), // spare
    DEF_TIM(TIM4,  CH1, PB6,  TIM_USE_ANY,   0, 0), // UART1 TX
    DEF_TIM(TIM4,  CH2, PB7,  TIM_USE_ANY,   0, 0), // UART1 RX
    DEF_TIM(TIM10, CH1, PB8,  TIM_USE_ANY,   0, 0), // GYRO_EXTI
    DEF_TIM(TIM8,  CH1, PC6,  TIM_USE_ANY,   0, 0), // UART6 RX
    DEF_TIM(TIM8,  CH2, PC7,  TIM_USE_ANY,   0, 0), // UART6 TX
};
