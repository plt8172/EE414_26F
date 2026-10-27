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


// integrated I2C pin mappings
#define ARDUINO_SCL1_PIN            15    // SCL signal pin for internal I2C communication
#define ARDUINO_SDA1_PIN            14    // SDA signal pin for internal I2C communication

// exposed I2C pin mappings
#define ARDUINO_SCL_PIN             2     // SCL signal pin for external I2C devices (A5)
#define ARDUINO_SDA_PIN             31    // SDA signal pin for external I2C devices (A4)


// Pullup resistor definition
#define PIN_VDD_ENV (22) //32*0+22
#define PIN_R_PULLUP (32) //32*1+0


#ifdef __cplusplus
}
#endif

#endif // ARDUINO_NANO_33_BLE
