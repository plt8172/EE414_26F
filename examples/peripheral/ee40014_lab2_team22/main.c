/**
 * source code for KAIST EE40014 lab2, 2026 Fall
 */


#include <stdio.h>
#include <string.h>
#include "boards.h"
#include "app_util_platform.h"
#include "app_error.h"

#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"
#include "nrf_delay.h"

#include "apds_9960.h"
#include "ssd_1306.h"


void board_power_init (void)
{
    // Sensor power & pullup resistor initialization
    nrf_gpio_pin_set(PIN_VDD_ENV);
    nrf_gpio_pin_set(PIN_R_PULLUP);
    // Power up and wait for voltage to rise
    nrf_gpio_cfg(
        PIN_VDD_ENV,
        NRF_GPIO_PIN_DIR_OUTPUT,
        NRF_GPIO_PIN_INPUT_DISCONNECT,
        NRF_GPIO_PIN_NOPULL,
        NRF_GPIO_PIN_S0H1,
        NRF_GPIO_PIN_NOSENSE
    );
    nrf_gpio_cfg(
        PIN_R_PULLUP,
        NRF_GPIO_PIN_DIR_OUTPUT,
        NRF_GPIO_PIN_INPUT_DISCONNECT,
        NRF_GPIO_PIN_NOPULL,
        NRF_GPIO_PIN_S0H1,
        NRF_GPIO_PIN_NOSENSE
    );
    nrf_delay_ms(4);
}


/* LAB 2: Show Me the Display */
int main(void)
{
    /**********************************************/
    /* All the initialization should be done here */
    // Please read the lab document carefully!
    board_power_init();

    APP_ERROR_CHECK(NRF_LOG_INIT(NULL));
    NRF_LOG_DEFAULT_BACKENDS_INIT();
    NRF_LOG_INFO("\r\nLab2 started.");
    NRF_LOG_FLUSH();

    apds9960_init();
    APP_ERROR_CHECK(ssd1306_init());

    bsp_board_init(BSP_INIT_LEDS);
    /**********************************************/

    while(true) {
        // Enable the Gesture Sensor
        enableGesture();
        handleGesture();

        /******************************************/
        /* Control the LEDs from detected gesture */
        int gesture = readGesture();

        bsp_board_leds_off();
        
        switch (gesture) {
            case GESTURE_UP:                            // red
                bsp_board_led_on(LED_R_IDX);
                APP_ERROR_CHECK(OLED_set_inverted(true));
                break;
            case GESTURE_DOWN:                          // blue
                bsp_board_led_on(LED_B_IDX);
                APP_ERROR_CHECK(OLED_set_inverted(false));
                break;
            case GESTURE_LEFT:                          // green
                bsp_board_led_on(LED_G_IDX);
                APP_ERROR_CHECK(OLED_show_logo());
                break;
            case GESTURE_RIGHT:                         // white
                bsp_board_leds_on();
                APP_ERROR_CHECK(OLED_show_clock());
                break;
            default:
                break;
        }

        if (gesture != GESTURE_NONE) {
            NRF_LOG_INFO("gesture: %d", gesture);
            NRF_LOG_FLUSH();
        }
        /******************************************/
    }
}
