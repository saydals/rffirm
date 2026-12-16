F7X2RE_TARGETS += $(TARGET)

FEATURES        += VCP SDCARD_SPI SDCARD_SDIO ONBOARDFLASH

TARGET_SRC = \
            drivers/accgyro/accgyro_spi_mpu6000.c \
            drivers/accgyro/accgyro_spi_icm20689.c \
            drivers/inverter.c \
            drivers/barometer/barometer_bmp280.c
