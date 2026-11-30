/**
 * source code for KAIST EE40014 projects, 2026 Fall
 * lab4: BLE & My Own Functionality
 */

#include "apds_9960.h"
#include "ssd_1306.h"

#include "cts.h"
#include "kws.h"

#include "app_error.h"
#include "app_timer.h"
#include "boards.h"
#include <stdint.h>

#include "nrf_delay.h"
#include "nrf_drv_gpiote.h"
#include "nrf_drv_timer.h"
#include "nrfx_pdm.h"

#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"

/******************************************************************************/
/********************************* Constants **********************************/
#define TICK_INTERVAL_MS 1000 // Tick timer period: 1 sec
#define POWER_UP_DELAY_MS 4   // Wait for sensor supply voltage to rise
#define LED_ON_MS 100         // LED on-time after a gesture

#define SECONDS_PER_DAY 86400
#define SCREEN_TIMEOUT_SEC 5  // Turn the OLED off after this idle time
#define GESTURE_TIMEOUT_SEC 3 // Return to proximity mode after this idle time
#define IDLE_COUNT_MAX 25     // Saturation value of idle counters (no overflow)

STATIC_ASSERT(GESTURE_TIMEOUT_SEC <= SCREEN_TIMEOUT_SEC,
              "Gesture timeout must be shorter than screen timeout");
STATIC_ASSERT(SCREEN_TIMEOUT_SEC < IDLE_COUNT_MAX,
              "Idle counters must saturate above the timeouts");

#define KWS_GATE_DBFS -90.0f // Skip inference on hops quieter than this

/******************************************************************************/
/****************************** Types & globals *******************************/
typedef enum { SCREEN_MODE_CLOCK = 0, SCREEN_MODE_GALLERY = 1 } screen_mode_t;

static const nrf_drv_timer_t m_tick_timer = NRF_DRV_TIMER_INSTANCE(1);
static const nrf_drv_timer_t m_led_timer = NRF_DRV_TIMER_INSTANCE(2);

/* Time counters (updated in tick_timer_handler) */
static volatile int clock_sec = 0;
static volatile int idle_sec = 0;
static volatile int gesture_idle_sec = 0;

/* Events from interrupt handlers */
static volatile bool tick_pending = false;
static volatile bool prox_pending = false;

/* APDS sensor & screen state */
static volatile bool is_gesture_mode = false;
static screen_mode_t screen_mode = SCREEN_MODE_CLOCK;
static bool is_clock_shown = true;
static int gallery_cat_num = 0; // cat currently selected in the gallery

/* Keyword spotting state */
static bool is_listening = false; // previous hop was fed to the spotter

/* PDM double buffer */
static int16_t pdm_buf[2][KWS_HOP];
static uint8_t pdm_next = 0;
static int16_t *volatile pdm_ready_buf = NULL;
static int pdm_released_count = 0;

/******************************************************************************/
/***************************** Interrupt handlers *****************************/
/**
 * PDM: hand a full buffer to the main loop and supply the next one.
 */
static void pdm_handler(nrfx_pdm_evt_t const *const p_evt) {
  if (p_evt->buffer_released) { // 1) full buffer
    // skip ~200 ms (10 x 20 ms) of start-up transient
    if (pdm_released_count < 10) {
      pdm_released_count++;
    } else {
      pdm_ready_buf = p_evt->buffer_released;
    }
  }

  if (p_evt->buffer_requested) { // 2) next buffer
    nrfx_pdm_buffer_set(pdm_buf[pdm_next], KWS_HOP);
    pdm_next ^= 1; // 0 <-> 1
  }
}

/**
 * APDS-9960 interrupt pin: proximity detected.
 */
static void int_pin_handler(nrf_drv_gpiote_pin_t pin,
                            nrf_gpiote_polarity_t action) {
  prox_pending = true;
}

/**
 * 1-sec tick: advance the clock and the idle counters.
 */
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

/**
 * One-shot LED timer expired: turn the gesture LEDs off.
 */
static void led_timer_handler(nrf_timer_event_t event_type, void *p_context) {
  bsp_board_leds_off();
  nrf_drv_timer_disable(&m_led_timer);
}

/******************************************************************************/
/******************************* Initialization *******************************/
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

/**
 * One-shot timer that turns the LEDs off LED_ON_MS after a gesture.
 * It is started by gesture_led_feedback() and stops itself on compare.
 */
static void led_timer_init(void) {
  uint32_t time_ticks;
  ret_code_t err_code;

  nrf_drv_timer_config_t timer_cfg = NRF_DRV_TIMER_DEFAULT_CONFIG;
  err_code = nrf_drv_timer_init(&m_led_timer, &timer_cfg, led_timer_handler);
  APP_ERROR_CHECK(err_code);
  time_ticks = nrf_drv_timer_ms_to_ticks(&m_led_timer, LED_ON_MS);
  nrf_drv_timer_extended_compare(&m_led_timer, NRF_TIMER_CC_CHANNEL0,
                                 time_ticks, NRF_TIMER_SHORT_COMPARE0_STOP_MASK,
                                 true);
}

static void pdm_init(void) {
  ret_code_t err_code;

  nrfx_pdm_config_t pdm_config =
      NRFX_PDM_DEFAULT_CONFIG(MIC_CLK_PIN, MIC_DOUT_PIN);
  err_code = nrfx_pdm_init(&pdm_config, pdm_handler);
  APP_ERROR_CHECK(err_code);

  // 1.280 MHz / 80 = 16 kHz (MP34DT06J needs >= 1.2 MHz clock).
  // nrfx in SDK 17.1 has no RATIO option, so set the register directly.
  NRF_PDM->RATIO = PDM_RATIO_RATIO_Ratio80 << PDM_RATIO_RATIO_Pos;

  err_code = nrfx_pdm_start();
  APP_ERROR_CHECK(err_code);
}

/******************************************************************************/
/******************************** Gesture mode ********************************/
/**
 * Update gesture-mode state after the gesture has been handled:
 * reset the idle counters on a gesture, and return to proximity mode
 * after GESTURE_TIMEOUT_SEC without gestures.
 */
static void gesture_mode_update(int gesture) {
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

/**
 * Show the detected gesture on the LEDs (both screen modes).
 * The LEDs are turned off by m_led_timer LED_ON_MS later; a new gesture
 * replaces the color and restarts the timer.
 */
static void gesture_led_feedback(int gesture) {
  if (gesture == GESTURE_NONE) {
    return;
  }

  bsp_board_leds_off();
  switch (gesture) {
  case GESTURE_UP: // red
    bsp_board_led_on(LED_R_IDX);
    break;
  case GESTURE_DOWN: // blue
    bsp_board_led_on(LED_B_IDX);
    break;
  case GESTURE_LEFT: // green
    bsp_board_led_on(LED_G_IDX);
    break;
  case GESTURE_RIGHT: // white
    bsp_board_leds_on();
    break;
  default:
    break;
  }

  // (re)start the one-shot timer from zero
  nrf_drv_timer_disable(&m_led_timer);
  nrf_drv_timer_clear(&m_led_timer);
  nrf_drv_timer_enable(&m_led_timer);
}

static void clock_handle_gesture(int gesture) {
  switch (gesture) {
  case GESTURE_UP:
    if (oled_set_inverted(true) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_set_inverted failed!");
    }
    break;
  case GESTURE_DOWN:
    if (oled_set_inverted(false) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_set_inverted failed!");
    }
    break;
  case GESTURE_LEFT:
    if (oled_show_logo() != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_show_logo failed!");
    }
    is_clock_shown = false;
    break;
  case GESTURE_RIGHT:
    if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_show_clock failed!");
    }
    is_clock_shown = true;
    break;
  default:
    break;
  }
}

static void gallery_handle_gesture(int gesture) {
  switch (gesture) {
  case GESTURE_UP:
  case GESTURE_RIGHT: // next cat
    gallery_cat_num = (gallery_cat_num + 1) % OLED_CAT_COUNT;
    break;
  case GESTURE_DOWN:
  case GESTURE_LEFT: // previous cat
    gallery_cat_num = (gallery_cat_num + OLED_CAT_COUNT - 1) % OLED_CAT_COUNT;
    break;
  default:
    break;
  }

  if (gesture != GESTURE_NONE) {
    if (oled_show_cat(gallery_cat_num) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_show_cat failed!");
    }
  }
}

/******************************************************************************/
/********************************* Wake word **********************************/
/**
 * Whether the current audio hop should be fed to the keyword spotter.
 * Audio is ignored while APDS is in gesture mode and while the gallery is
 * shown; the spotter keeps listening while the screen is off.
 */
static bool audio_should_listen(void) {
  return !is_gesture_mode && screen_mode == SCREEN_MODE_CLOCK;
}

/**
 * Enter the gallery after the wake word is detected.
 * If the panel is off, the cat is drawn first and the panel is turned on
 * afterwards (same order as prox_process() does for the clock).
 * The clock-mode inversion is kept as it is.
 */
static void gallery_enter(void) {
  NRF_LOG_INFO("Wake word detected: gallery mode");

  idle_sec = 0;
  screen_mode = SCREEN_MODE_GALLERY;
  is_clock_shown = false;

  if (oled_show_cat(gallery_cat_num) != NRF_SUCCESS) {
    NRF_LOG_INFO("oled_show_cat failed!");
  }
  if (!oled_is_display_on()) {
    oled_display_on();
  }
}

/**
 * Run inference every KWS_STRIDE_HOPS hops once the feature ring buffer is
 * full, and enter the gallery on a detection.
 * Quiet hops (below KWS_GATE_DBFS) skip inference; kws_detect(0) is still
 * called so that two loud windows separated by silence are not counted as
 * consecutive detections.
 */
static void wake_word_check(float dbfs) {
  if (!kws_ready() || kws_hop_count() % KWS_STRIDE_HOPS != 0) {
    return;
  }

  if (dbfs < KWS_GATE_DBFS) {
    kws_detect(0.0f);
    return;
  }

  float probs[KWS_N_CLASSES];
  float p_wake = kws_infer(probs);
  // classes: wake, other, noise (percent, for tuning)
  NRF_LOG_INFO("kws: %d %d %d (dbfs %d)", (int)(probs[0] * 100),
               (int)(probs[1] * 100), (int)(probs[2] * 100), (int)dbfs);

  if (kws_detect(p_wake)) {
    gallery_enter();
  }
}

/******************************************************************************/
/***************************** Main loop handlers *****************************/
/**
 * Feed a filled PDM buffer to the keyword spotter.
 */
static void audio_process(void) {
  if (!pdm_ready_buf) {
    return;
  }
  int16_t *p = pdm_ready_buf;
  pdm_ready_buf = NULL;

  if (!audio_should_listen()) {
    is_listening = false; // drop this hop
    return;
  }
  if (!is_listening) {
    // first hop after audio was ignored: do not mix old and new audio
    kws_reset();
    is_listening = true;
  }

  float dbfs = kws_push_hop(p);
  wake_word_check(dbfs);
}

/**
 * 1-sec tick: screen timeout and clock redraw.
 * The clock is not redrawn while the screen is off; prox_process() redraws
 * it when the screen wakes up.
 */
static void tick_process(void) {
  if (!tick_pending) {
    return;
  }
  if (idle_sec == SCREEN_TIMEOUT_SEC) {
    oled_display_off();
    screen_mode = SCREEN_MODE_CLOCK;
    is_clock_shown = true;
  }
  if (is_clock_shown && oled_is_display_on()) {
    if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_show_clock failed!");
    }
  }
  tick_pending = false;
}

/**
 * Proximity interrupt: wake the screen and switch APDS to gesture mode.
 */
static void prox_process(void) {
  if (!prox_pending) {
    return;
  }
  prox_pending = false;
  idle_sec = 0;
  if (!oled_is_display_on()) {
    // waking up from the screen timeout: draw the current time first
    // (GDDRAM still holds the old content), then turn the panel on
    if (is_clock_shown) {
      if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
        NRF_LOG_INFO("oled_show_clock failed!");
      }
    }
    oled_display_on();
  }
  if (!apds_switch_to_gesture()) {
    NRF_LOG_INFO("Switching to gesture mode failed!");
  } else {
    is_gesture_mode = true;
    gesture_idle_sec = 0;
  }
}

/**
 * Control the LEDs and screen from the detected gesture.
 */
static void gesture_process(void) {
  if (!is_gesture_mode) {
    return;
  }
  apds_handle_gesture();
  int gesture = apds_read_gesture();

  gesture_led_feedback(gesture);

  switch (screen_mode) {
  case SCREEN_MODE_CLOCK:
    clock_handle_gesture(gesture);
    break;
  case SCREEN_MODE_GALLERY:
    gallery_handle_gesture(gesture);
    break;
  }

  gesture_mode_update(gesture);
}

/******************************************************************************/
/************************ LAB 4: BLE & Custom Functios ************************/
int main(void) {
  /****** initialization processes ******/
  bool erase_bonds = false;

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
  led_timer_init();
  APP_ERROR_CHECK(app_timer_init());

  kws_init();
  pdm_init();

  ble_stack_init();
  gap_params_init();
  gatt_init();
  db_discovery_init();
  advertising_init();
  peer_manager_init();
  services_init();
  conn_params_init();
  /**************************************/

  advertising_start(erase_bonds);

  if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
    NRF_LOG_INFO("oled_show_clock failed!");
  }

  while (true) {
    audio_process();
    tick_process();
    prox_process();
    gesture_process();

    // cts process functionality
    uint32_t t = update_clock();
    if (t != UINT32_MAX) {
      clock_sec = t;
      if (!oled_is_display_on()) {
        if (is_clock_shown) {
          if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
            NRF_LOG_INFO("oled_show_clock failed!");
          }
        }
        oled_display_on();
        idle_sec = 0;
        gesture_idle_sec = 0;
      }
    }
  }
}
