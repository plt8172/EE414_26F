/**
 * source code for KAIST EE40014 projects, 2026 Fall
 * lab4: BLE & My Own Functionality
 */

#include "app_error.h"
#include "app_util.h"
#include "app_util_platform.h"
#include "boards.h"

#include "nrf_delay.h"
#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"

#include "nrf_drv_gpiote.h"
#include "nrf_drv_timer.h"
#include "nrfx_pdm.h"

#include "apds_9960.h"
#include "ssd_1306.h"

#define TICK_INTERVAL_MS 1000 // Tick timer period: 1 sec
#define POWER_UP_DELAY_MS 4   // Wait for sensor supply voltage to rise
#define LED_BLINK_MS 50       // LED on-time after UP/DOWN gestures

#define SECONDS_PER_DAY 86400
#define SCREEN_TIMEOUT_SEC 5  // Turn the OLED off after this idle time
#define GESTURE_TIMEOUT_SEC 3 // Return to proximity mode after this idle time
#define IDLE_COUNT_MAX 10     // Saturation value of idle counters (no overflow)

#define KWS_HOP_SIZE 320

STATIC_ASSERT(GESTURE_TIMEOUT_SEC < SCREEN_TIMEOUT_SEC,
              "Gesture timeout must be shorter than screen timeout");
STATIC_ASSERT(SCREEN_TIMEOUT_SEC < IDLE_COUNT_MAX,
              "Idle counters must saturate above the timeouts");

static const nrf_drv_timer_t m_tick_timer = NRF_DRV_TIMER_INSTANCE(0);

static volatile int idle_sec = 0;
static volatile int clock_sec = 0;

static volatile bool is_gesture_mode = false;
static volatile int gesture_idle_sec = 0;

static volatile bool tick_pending = false;
static volatile bool prox_pending = false;

static bool is_clock_shown = true;

static int16_t pdm_buf[2][KWS_HOP_SIZE];
static uint8_t next = 0;
static int16_t *volatile ready_buf = NULL;

static int num_released = 0;

static void pdm_handler(nrfx_pdm_evt_t const *const p_evt) {
  if (p_evt->buffer_released) { // 1) full buffer
    if (num_released < 10) {
      num_released++;
    } else {
      ready_buf = p_evt->buffer_released;
    }
  }

  if (p_evt->buffer_requested) { // 2) next buffer
    nrfx_pdm_buffer_set(pdm_buf[next], KWS_HOP_SIZE);
    next ^= 1; // 0 <-> 1
  }
}

static void int_pin_handler(nrf_drv_gpiote_pin_t pin,
                            nrf_gpiote_polarity_t action) {
  prox_pending = true;
}

static void tick_timer_handler(nrf_timer_event_t event_type, void *p_context) {
  // count idle seconds for the screen timeout
  if (idle_sec < IDLE_COUNT_MAX) {
    idle_sec++;
  }

  // tick the oled clock
  if (clock_sec < SECONDS_PER_DAY - 1) { // 23:59:59
    clock_sec++;
  } else {
    clock_sec = 0;
  }
  tick_pending = true;

  if (is_gesture_mode) {
    if (gesture_idle_sec < IDLE_COUNT_MAX) {
      gesture_idle_sec++;
    }
  }
}

static void log_if_failed(ret_code_t err_code, const char *func_name) {
  if (err_code != NRF_SUCCESS) {
    NRF_LOG_INFO("%s failed!", func_name);
  }
}

static void board_power_init(void) {
  // Sensor, pullup resistor & microphone power initialization
  nrf_gpio_pin_set(ENV_VDD_PIN);
  nrf_gpio_pin_set(I2C1_PULLUP_PIN);
  nrf_gpio_pin_set(MIC_VDD_PIN);
  // Power up and wait for voltage to rise
  nrf_gpio_cfg(ENV_VDD_PIN, NRF_GPIO_PIN_DIR_OUTPUT,
               NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL,
               NRF_GPIO_PIN_S0H1, NRF_GPIO_PIN_NOSENSE);
  nrf_gpio_cfg(I2C1_PULLUP_PIN, NRF_GPIO_PIN_DIR_OUTPUT,
               NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL,
               NRF_GPIO_PIN_S0H1, NRF_GPIO_PIN_NOSENSE);
  nrf_gpio_cfg(MIC_VDD_PIN, NRF_GPIO_PIN_DIR_OUTPUT,
               NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL,
               NRF_GPIO_PIN_S0H1, NRF_GPIO_PIN_NOSENSE);
  nrf_delay_ms(POWER_UP_DELAY_MS);
}

static void int_pin_init(void) {
  ret_code_t err_code;

  err_code = nrf_drv_gpiote_init();
  APP_ERROR_CHECK(err_code);

  nrf_drv_gpiote_in_config_t in_config = GPIOTE_CONFIG_IN_SENSE_HITOLO(true);
  in_config.pull = NRF_GPIO_PIN_PULLUP;

  err_code = nrf_drv_gpiote_in_init(APDS_INT_PIN, &in_config, int_pin_handler);
  APP_ERROR_CHECK(err_code);

  nrf_drv_gpiote_in_event_enable(APDS_INT_PIN, true);
}

static void tick_timer_init(void) {
  uint32_t time_ticks;
  ret_code_t err_code;

  // Configure m_tick_timer; Modified from TIMER_LED in timer example
  nrf_drv_timer_config_t timer_cfg = NRF_DRV_TIMER_DEFAULT_CONFIG;
  err_code = nrf_drv_timer_init(&m_tick_timer, &timer_cfg, tick_timer_handler);
  APP_ERROR_CHECK(err_code);
  time_ticks = nrf_drv_timer_ms_to_ticks(&m_tick_timer, TICK_INTERVAL_MS);
  nrf_drv_timer_extended_compare(&m_tick_timer, NRF_TIMER_CC_CHANNEL0,
                                 time_ticks,
                                 NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK, true);
  nrf_drv_timer_enable(&m_tick_timer);
}

static void pdm_init(void) {
  ret_code_t err_code;

  nrfx_pdm_config_t pdm_config =
      NRFX_PDM_DEFAULT_CONFIG(MIC_CLK_PIN, MIC_DOUT_PIN);
  err_code = nrfx_pdm_init(&pdm_config, pdm_handler);
  APP_ERROR_CHECK(err_code);

  err_code = nrfx_pdm_start();
  APP_ERROR_CHECK(err_code);
}

/* LAB 4: BLE & My Own Functionality */
int main(void) {
  /**********************************************/
  /* All the initialization should be done here */
  // Please read the lab document carefully!
  board_power_init();

  APP_ERROR_CHECK(NRF_LOG_INIT(NULL));
  NRF_LOG_DEFAULT_BACKENDS_INIT();
  NRF_LOG_INFO("\r\nLab4 started.");
  NRF_LOG_FLUSH();

  apds_init();
  oled_init();
  bsp_board_init(BSP_INIT_LEDS);

  int_pin_init();
  tick_timer_init();
  pdm_init();
  /**********************************************/

  log_if_failed(oled_show_clock(clock_sec), "oled_show_clock");

  while (true) {
    if (ready_buf) {
      int16_t *p = ready_buf;
      ready_buf = NULL;
    }

    if (tick_pending) {
      if (idle_sec == SCREEN_TIMEOUT_SEC) {
        oled_display_off();
      }
      if (is_clock_shown) {
        log_if_failed(oled_show_clock(clock_sec), "oled_show_clock");
      }
      tick_pending = false;
    }
    if (prox_pending) {
      prox_pending = false;
      idle_sec = 0;
      oled_display_on();
      if (!apds_switch_to_gesture()) {
        NRF_LOG_INFO("Switching to gesture mode failed!");
      } else {
        is_gesture_mode = true;
        gesture_idle_sec = 0;
      }
    }

    /******************************************/
    /* Control the LEDs from detected gesture */
    bsp_board_leds_off();

    if (is_gesture_mode) {
      apds_handle_gesture();
      int gesture = apds_read_gesture();
      switch (gesture) {
      case GESTURE_UP: // red
        bsp_board_led_on(LED_R_IDX);
        log_if_failed(oled_set_inverted(true), "oled_set_inverted");
        nrf_delay_ms(LED_BLINK_MS);
        break;
      case GESTURE_DOWN: // blue
        bsp_board_led_on(LED_B_IDX);
        log_if_failed(oled_set_inverted(false), "oled_set_inverted");
        nrf_delay_ms(LED_BLINK_MS);
        break;
      case GESTURE_LEFT: // green
        bsp_board_led_on(LED_G_IDX);
        log_if_failed(oled_show_logo(), "oled_show_logo");
        is_clock_shown = false;
        break;
      case GESTURE_RIGHT: // white
        bsp_board_leds_on();
        log_if_failed(oled_show_clock(clock_sec), "oled_show_clock");
        is_clock_shown = true;
        break;
      default:
        break;
      }
      if (gesture != GESTURE_NONE) {
        idle_sec = 0;
        gesture_idle_sec = 0;
      }
      if (gesture_idle_sec > GESTURE_TIMEOUT_SEC) {
        if (!apds_switch_to_prox()) {
          NRF_LOG_INFO("Switching to proximity mode failed!");
        } else {
          is_gesture_mode = false;
        }
      }
    }
    /******************************************/
  }
}
