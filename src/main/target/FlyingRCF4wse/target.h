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

#pragma once

#define TARGET_BOARD_IDENTIFIER "FR4W"
#define USBD_PRODUCT_STRING     "FlyingRCF4wse"

#define LED0_PIN                PA14
#define LED1_PIN                PA13

#define USE_BEEPER
#define BEEPER_PIN              PB9
#define BEEPER_INVERTED

#define ENABLE_DSHOT_DMAR       DSHOT_DMAR_AUTO
#define DSHOT_BITBANG_DEFAULT   DSHOT_BITBANG_AUTO

// *************** Gyro & ACC ********************** (ICM42688P on SPI1)
#define USE_SPI
#define USE_SPI_DEVICE_1
#define USE_SPI_DEVICE_2

#define SPI1_SCK_PIN            PA5
#define SPI1_MISO_PIN           PB4
#define SPI1_MOSI_PIN           PA7

#define SPI2_SCK_PIN            PB13
#define SPI2_MISO_PIN           PC2
#define SPI2_MOSI_PIN           PC3

#define GYRO_1_CS_PIN           PC14
#define GYRO_1_SPI_INSTANCE     SPI1
#define GYRO_1_EXTI_PIN         PC15
#define GYRO_1_ALIGN            CW270_DEG_FLIP

#define USE_GYRO
#define USE_GYRO_SPI_ICM42688P
#define USE_ACC
#define USE_ACC_SPI_ICM42688P

// *************** I2C ******************************* (onboard baro SPL06-001 @0x76 on I2C1, DPS310 compatible)
#define USE_I2C
#define USE_I2C_DEVICE_1
#define USE_I2C_PULLUP

#define I2C1_SCL                PB8
#define I2C1_SDA                PB7
#define I2C1_CLOCKSPEED         400

// *************** Baro **************************** (onboard SPL06-001 @0x76, DPS310 compatible)
#define USE_BARO
#define DEFAULT_BARO_DPS310
#define USE_BARO_DPS310
#define BARO_I2C_INSTANCE       I2CDEV_1

// *************** UART ******************************
#define USE_FLASHFS
#define USE_FLASH_M25P16
#define FLASH_CS_PIN            PC13
#define FLASH_SPI_INSTANCE      SPI2

#define USE_SDCARD
#define USE_SDCARD_SPI
#define SDCARD_SPI_INSTANCE     SPI2
#define SDCARD_SPI_CS_PIN       PC1

// *************** UART ******************************
#define USE_VCP

#define USE_UART1
#define UART1_TX_PIN            PA9
#define UART1_RX_PIN            PA10

#define USE_UART2
#define UART2_TX_PIN            PA2
#define UART2_RX_PIN            PA3

#define USE_UART3
#define UART3_TX_PIN            PC10
#define UART3_RX_PIN            PC11

#define USE_UART4
#define UART4_TX_PIN            PA0
#define UART4_RX_PIN            PA1

#define USE_UART5
#define UART5_TX_PIN            PC12
#define UART5_RX_PIN            PD2

#define SERIAL_PORT_COUNT       6

#define DEFAULT_RX_FEATURE      FEATURE_RX_SERIAL
#define SERIALRX_PROVIDER       SERIALRX_SBUS
#define SERIALRX_UART           SERIAL_PORT_USART2

// *************** ADC *******************************
#define USE_ADC
#define ADC_INSTANCE            ADC1
#define ADC1_DMA_OPT            1

#define VBAT_ADC_PIN            PC4
#define CURRENT_METER_ADC_PIN   PC5
#define RSSI_ADC_PIN            PB0
#define EXTERNAL1_ADC_PIN       PC0

#define DEFAULT_VOLTAGE_METER_SOURCE    VOLTAGE_METER_ADC
#define DEFAULT_CURRENT_METER_SOURCE    CURRENT_METER_ADC
#define DEFAULT_VOLTAGE_METER_SCALE     210
#define DEFAULT_CURRENT_METER_SCALE     150

// *************** Features **************************
#define DEFAULT_FEATURES        (FEATURE_LED_STRIP)

// *************** PINIO *****************************
#define PINIO1_PIN              PA4
#define PINIO1_BOX              40
#define PINIO2_PIN              PB5
#define PINIO2_BOX              41

// *************** GPIO ******************************
#define TARGET_IO_PORTA         0xffff
#define TARGET_IO_PORTB         0xffff
#define TARGET_IO_PORTC         0xffff
#define TARGET_IO_PORTD         (BIT(2))

// *************** Timers ****************************
#define USABLE_TIMER_CHANNEL_COUNT 8
#define USED_TIMERS             (TIM_N(1) | TIM_N(2) | TIM_N(3) | TIM_N(8) | TIM_N(9) | TIM_N(11))
