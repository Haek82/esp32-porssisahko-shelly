#pragma once
#include <stdint.h>

#include "esp_err.h"

#define BRD_IOEXT_ADDR 0x24
#define BRD_IOEXT_REG_MODE 0x02
#define BRD_IOEXT_REG_OUT 0x03
#define BRD_IOEXT_REG_IN 0x04
#define BRD_IOEXT_REG_PWM 0x05
#define BRD_IOEXT_REG_ADC 0x06
#define BRD_I2C_TIMEOUT_MS 100
