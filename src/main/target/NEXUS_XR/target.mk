F7X2RE_TARGETS  += $(TARGET)
FEATURES        += VCP ONBOARDFLASH

# RDMS-NEXUS_XR.config has no '#define USE_*' block (unified target config),
# so the sensor chips are unknown and must be auto-detected at runtime.
# Include the full sensor driver set, same as STM32_UNIFIED.
TARGET_SRC = \
    $(addprefix drivers/accgyro/,$(notdir $(wildcard $(SRC_DIR)/drivers/accgyro/*.c))) \
    $(ROOT)/lib/main/BoschSensortec/BMI270-Sensor-API/bmi270_maximum_fifo.c \
    $(addprefix drivers/barometer/,$(notdir $(wildcard $(SRC_DIR)/drivers/barometer/*.c)))
