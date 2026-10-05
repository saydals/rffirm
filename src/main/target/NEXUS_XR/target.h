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

#define TARGET_BOARD_IDENTIFIER "NEXR"
#define USBD_PRODUCT_STRING     "NEXUS_XR"

#define LED0_PIN                PC10
#define LED1_PIN                PC11

// *************** Gyro & ACC **********************
// The source config (RDMS-NEXUS_XR.config) is a unified-target config and
// does not name the sensor chips, so the full driver set is included for
// runtime detection.
#define USE_SPI
#define USE_SPI_DEVICE_1

#define SPI1_SCK_PIN            PA5
#define SPI1_MISO_PIN           PA6
#define SPI1_MOSI_PIN           PA7

#define GYRO_1_CS_PIN           PA4
#define GYRO_1_ACC_CS_PIN       PB2
#define GYRO_1_SPI_INSTANCE     SPI1
#define GYRO_1_EXTI_PIN         PB8
#define GYRO_1_CLKIN_PIN        PB9
#define GYRO_1_ALIGN            CW180_DEG

#define USE_GYRO_CLK

#define USE_GYRO
#define USE_GYRO_SPI_MPU6000
#define USE_GYRO_SPI_MPU6500
#define USE_GYRO_SPI_ICM20689
#define USE_GYRO_SPI_ICM42605
#define USE_GYRO_SPI_ICM42688P

#define USE_ACC
#define USE_ACC_SPI_MPU6000
#define USE_ACC_SPI_MPU6500
#define USE_ACC_SPI_ICM20689
#define USE_ACC_SPI_ICM42605
#define USE_ACC_SPI_ICM42688P

#define USE_ACCGYRO_BMI270
#define USE_ACCGYRO_SPI_BMI323
#define USE_ACCGYRO_SPI_BMI088

// *************** Baro ****************************
// baro_hardware = AUTO on I2C3
#define USE_I2C
#define USE_I2C_DEVICE_3
#define I2C3_SCL                PA8
#define I2C3_SDA                PC9

#define USE_BARO
#define BARO_I2C_INSTANCE       I2CDEV_3
#define USE_BARO_BMP085
#define USE_BARO_BMP280
#define USE_BARO_BMP388
#define USE_BARO_BMP581
#define USE_BARO_DPS310
#define USE_BARO_MS5611
#define USE_BARO_QMP6988

// *************** FLASH ***************************
#define USE_SPI_DEVICE_2
#define SPI2_SCK_PIN            PB13
#define SPI2_MISO_PIN           PB14
#define SPI2_MOSI_PIN           PB15

#define USE_FLASHFS
#define FLASH_CS_PIN            PB12
#define FLASH_SPI_INSTANCE      SPI2
#define USE_FLASH_M25P16
#define USE_FLASH_W25N01G
#define USE_FLASH_W25M
#define USE_FLASH_W25M512
#define USE_FLASH_W25M02G

// *************** UART ****************************
#define USE_VCP

#define USE_UART1
#define UART1_TX_PIN            PB6
#define UART1_RX_PIN            PB7

// UART2 is RX only on this board (no TX pin assigned)
#define USE_UART2
#define UART2_RX_PIN            PA3

#define USE_UART3
#define UART3_TX_PIN            PB11
#define UART3_RX_PIN            PB10

#define USE_UART4
#define UART4_TX_PIN            PA1
#define UART4_RX_PIN            PA0

#define USE_UART5
#define UART5_TX_PIN            PC12
#define UART5_RX_PIN            PD2

#define USE_UART6
#define UART6_TX_PIN            PC7
#define UART6_RX_PIN            PC6

#define SERIAL_PORT_COUNT       7       // VCP + UART1,2,3,4,5,6

#define DEFAULT_RX_FEATURE      FEATURE_RX_SERIAL
#define SERIALRX_PROVIDER       SERIALRX_CRSF
#define SERIALRX_UART           SERIAL_PORT_UART5

// *************** ADC *****************************
// ADC_BEC (PC1) and ADC_BUS (PC2) have no target.h macro in Rotorflight.
// They are runtime-only and must be assigned from the CLI:
//     resource ADC_BEC 1 C01
//     resource ADC_BUS 1 C02
#define USE_ADC
#define ADC_INSTANCE            ADC1
#define ADC1_DMA_OPT            0

#define VBAT_ADC_PIN            PC0

#define DEFAULT_VOLTAGE_METER_SOURCE    VOLTAGE_METER_ADC

// *************** PINIO ***************************
#define USE_PINIO
#define PINIO1_PIN              PC8

// *************** RPM sensor **********************
#define USE_FREQ_SENSOR

// *************** others **************************
#define TARGET_IO_PORTA         0xffff
#define TARGET_IO_PORTB         0xffff
#define TARGET_IO_PORTC         0xffff
#define TARGET_IO_PORTD         (BIT(2))

#define USABLE_TIMER_CHANNEL_COUNT 16
#define USED_TIMERS             (TIM_N(1)|TIM_N(2)|TIM_N(3)|TIM_N(4)|TIM_N(5)|TIM_N(8)|TIM_N(9)|TIM_N(10)|TIM_N(11))
