#ifndef ARDUINO_NANO_33_BLE
#define ARDUINO_NANO_33_BLE

#ifdef __cplusplus
extern "C" {
#endif

#include "nrf_gpio.h"

// LEDs definitions for Arduino Nano 33 BLE
#define LEDS_NUMBER    3

#define LED_R          NRF_GPIO_PIN_MAP(0,24)
#define LED_G          NRF_GPIO_PIN_MAP(0,16)
#define LED_B          NRF_GPIO_PIN_MAP(0,6)

#define LEDS_ACTIVE_STATE 0

#define LEDS_LIST { LED_R, LED_G, LED_B }

#define LED_R_IDX 0
#define LED_G_IDX 1
#define LED_B_IDX 2

// Arduino board mappings
#define ARDUINO_SCL_PIN             15    // SCL signal pin
#define ARDUINO_SDA_PIN             14    // SDA signal pin

#ifdef __cplusplus
}
#endif

#endif // ARDUINO_NANO_33_BLE
