/**
 * source code for KAIST EE40014 projects, 2026 Fall
 * lab3: clock ticking
 * reference: $(SDK_ROOT)/examples/peripheral/
 */

#define PIN_IN NRF_GPIO_PIN_MAP(0, 19)

#include "app_error.h"
#include "app_util_platform.h"
#include "boards.h"

#include "nrf_delay.h"
#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"

#include "nrf_drv_gpiote.h"
#include "nrf_drv_timer.h"

#include "apds_9960.h"
#include "ssd_1306.h"

const nrf_drv_timer_t TIMER_OLED = NRF_DRV_TIMER_INSTANCE(0);

volatile int timer_sleep = 0;
volatile int timer_clock = 0;

volatile bool gesture_mode = false;
volatile int timer_gesture = 0;

volatile bool flag_timer = false;
volatile bool flag_prox = false;

bool show_clock = true;

void in_pin_handler(nrf_drv_gpiote_pin_t pin, nrf_gpiote_polarity_t action) {
  NRF_LOG_INFO("proximity engine working")
  flag_prox = true;
}

static void gpio_init(void) {
  ret_code_t err_code;

  err_code = nrf_drv_gpiote_init();
  APP_ERROR_CHECK(err_code);

  nrf_drv_gpiote_in_config_t in_config = GPIOTE_CONFIG_IN_SENSE_HITOLO(true);
  in_config.pull = NRF_GPIO_PIN_PULLUP;

  err_code = nrf_drv_gpiote_in_init(PIN_IN, &in_config, in_pin_handler);
  APP_ERROR_CHECK(err_code);

  nrf_drv_gpiote_in_event_enable(PIN_IN, true);
}

void board_power_init(void) {
  // Sensor power & pullup resistor initialization
  nrf_gpio_pin_set(PIN_VDD_ENV);
  nrf_gpio_pin_set(PIN_R_PULLUP);
  // Power up and wait for voltage to rise
  nrf_gpio_cfg(PIN_VDD_ENV, NRF_GPIO_PIN_DIR_OUTPUT,
               NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL,
               NRF_GPIO_PIN_S0H1, NRF_GPIO_PIN_NOSENSE);
  nrf_gpio_cfg(PIN_R_PULLUP, NRF_GPIO_PIN_DIR_OUTPUT,
               NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL,
               NRF_GPIO_PIN_S0H1, NRF_GPIO_PIN_NOSENSE);
  nrf_delay_ms(4);
}

void timer_oled_event_handler(nrf_timer_event_t event_type, void *p_context) {
  // count the sleep timer
  if (timer_sleep < 10) // 5보다 큰 임의 값 (오버플로우 방지)
    timer_sleep++;

  // tick the oled clock
  if (timer_clock < 86399) // 24:00:00
    timer_clock++;
  else
    timer_clock = 0;
  flag_timer = true;

  if (gesture_mode) {
    if (timer_gesture < 10)
      timer_gesture++;
  }
}

/* LAB 3: Clock Ticking */
int main(void) {
  uint32_t time_ms = 1000; // timer tick: 1 sec
  uint32_t time_ticks;
  uint32_t err_code = NRF_SUCCESS;

  /**********************************************/
  /* All the initialization should be done here */
  // Please read the lab document carefully!
  board_power_init();

  APP_ERROR_CHECK(NRF_LOG_INIT(NULL));
  NRF_LOG_DEFAULT_BACKENDS_INIT();
  NRF_LOG_INFO("\r\nLab3 started.");
  NRF_LOG_FLUSH();

  apds9960_init();
  ssd1306_init();
  bsp_board_init(BSP_INIT_LEDS);

  gpio_init();

  // Configure TIMER_OLED; Modified from TIMER_LED in timer example
  nrf_drv_timer_config_t timer_cfg = NRF_DRV_TIMER_DEFAULT_CONFIG;
  err_code =
      nrf_drv_timer_init(&TIMER_OLED, &timer_cfg, timer_oled_event_handler);
  APP_ERROR_CHECK(err_code);
  time_ticks = nrf_drv_timer_ms_to_ticks(&TIMER_OLED, time_ms);
  nrf_drv_timer_extended_compare(&TIMER_OLED, NRF_TIMER_CC_CHANNEL0, time_ticks,
                                 NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK, true);
  nrf_drv_timer_enable(&TIMER_OLED);
  /**********************************************/

  int gesture;
  OLED_show_clock(timer_clock);

  while (true) {
    if (flag_timer) {
      if (timer_sleep == 5)
        ssd1306_display_off();
      if (show_clock)
        OLED_show_clock(timer_clock);
      flag_timer = false;
    }

    /******************************************/

    if (flag_prox) {
      flag_prox = false;
      timer_sleep = 0;
      ssd1306_display_on();
      bool success = apds_switch_to_gesture();
      if (!success) {
        NRF_LOG_INFO("Switching to gesture mode failed!");
      }
      else {
        gesture_mode = true;
        timer_gesture = 0;
      }
    }

    /* Control the LEDs from detected gesture */
    bsp_board_leds_off();

    if (gesture_mode) {
      handleGesture();
      gesture = readGesture();
      switch (gesture) {
        case GESTURE_UP: // red
          bsp_board_led_on(LED_R_IDX);
          err_code = OLED_set_inverted(true);
          if (err_code != NRF_SUCCESS)
            NRF_LOG_INFO("OLED_set_inverted failed!");
          break;
        case GESTURE_DOWN: // blue
          bsp_board_led_on(LED_B_IDX);
          err_code = OLED_set_inverted(false);
          if (err_code != NRF_SUCCESS)
            NRF_LOG_INFO("OLED_set_inverted failed!");
          break;
        case GESTURE_LEFT: // green
          bsp_board_led_on(LED_G_IDX);
          err_code = OLED_show_logo();
          if (err_code != NRF_SUCCESS)
            NRF_LOG_INFO("OLED_show_logo failed!");
          show_clock = false;
          break;
        case GESTURE_RIGHT: // white
          bsp_board_leds_on();
          err_code = OLED_show_clock(timer_clock);
          if (err_code != NRF_SUCCESS)
            NRF_LOG_INFO("OLED_show_clock failed!");
          show_clock = true;
          break;
        default:
          break;
        }
      if (gesture != GESTURE_NONE) {
        timer_sleep = 0;
        timer_gesture = 0;
      }
      if (timer_gesture > 3) // Arbitrary value; Smaller than screen timeout
      {
        if (!apds_switch_to_prox()) {
          NRF_LOG_INFO("Switching to proximity mode failed!");
        }
        else gesture_mode = false;
      }
    }
    /******************************************/
  }
}
