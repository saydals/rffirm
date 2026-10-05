F411_TARGETS    += $(TARGET)
FEATURES        += VCP

TARGET_SRC = \
    drivers/accgyro/accgyro_spi_bmi270.c \
    $(ROOT)/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c \
    drivers/barometer/barometer_dps310.c \
    drivers/max7456.c
