/**
 * Board definitions for Arduino Nano 33 BLE Sense Rev2 (nRF52840)
 */

#ifndef ARDUINO_NANO_33_BLE_H
#define ARDUINO_NANO_33_BLE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "nrf_gpio.h"

// LED definitions (BSP)
#define LEDS_NUMBER 3
#define LEDS_ACTIVE_STATE 0

#define LED_R NRF_GPIO_PIN_MAP(0, 24)
#define LED_G NRF_GPIO_PIN_MAP(0, 16)
#define LED_B NRF_GPIO_PIN_MAP(0, 6)

#define LEDS_LIST {LED_R, LED_G, LED_B}
#define LED_R_IDX 0
#define LED_G_IDX 1
#define LED_B_IDX 2

// Internal I2C bus (on-board sensors)
#define ARDUINO_SCL1_PIN NRF_GPIO_PIN_MAP(0, 15)
#define ARDUINO_SDA1_PIN NRF_GPIO_PIN_MAP(0, 14)

// External I2C bus (header pins A5/A4)
#define ARDUINO_SCL_PIN NRF_GPIO_PIN_MAP(0, 2)  // A5
#define ARDUINO_SDA_PIN NRF_GPIO_PIN_MAP(0, 31) // A4

// Sensor power and internal I2C pull-up enable (drive HIGH to enable)
// Power supply for on-board sensors
#define ENV_VDD_PIN NRF_GPIO_PIN_MAP(0, 22)
// Pull-up resistors on internal I2C bus
#define I2C1_PULLUP_PIN NRF_GPIO_PIN_MAP(1, 0)

// APDS-9960 gesture/proximity sensor
#define APDS_INT_PIN NRF_GPIO_PIN_MAP(0, 19) // Interrupt output (active low)

// MP34DT06JTR PDM microphone
// Microphone power (drive HIGH to enable)
#define MIC_VDD_PIN NRF_GPIO_PIN_MAP(0, 17)
// PDM clock (nRF PDM CLK)
#define MIC_CLK_PIN NRF_GPIO_PIN_MAP(0, 26)
// Mic DOUT -> nRF PDM DIN
#define MIC_DOUT_PIN NRF_GPIO_PIN_MAP(0, 25)

#ifdef __cplusplus
}
#endif

#endif // ARDUINO_NANO_33_BLE_H
