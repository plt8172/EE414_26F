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
#include "app_scheduler.h"
#include "app_util_platform.h"
#include "nrf_atomic.h"
#include "nrf_pwr_mgmt.h"
#include "audio_stream.h"
#include "watch_wait.h"

#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"

/******************************************************************************/
/********************************* Constants **********************************/
#define LAB4_RTC_RUNTIME 1
#define GESTURE_POLL_MS 40
#define TICK_INTERVAL_MS 1000 // Tick timer period: 1 sec
#define POWER_UP_DELAY_MS 4   // Wait for sensor supply voltage to rise
#define LED_ON_MS 100         // LED on-time after a gesture

#define SECONDS_PER_DAY 86400
#define SCREEN_TIMEOUT_SEC 5 // Turn the OLED off after this idle time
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

APP_TIMER_DEF(m_tick_timer);
APP_TIMER_DEF(m_led_timer);
APP_TIMER_DEF(m_gesture_timer);

/* Application state is owned by main context. */
static int clock_sec = 0;
static int idle_sec = 0;
static int gesture_idle_sec = 0;

/* Events from interrupt handlers */
static nrf_atomic_u32_t tick_pending;
static volatile bool prox_pending = false;

/* APDS sensor & screen state */
static bool is_gesture_mode = false;
static screen_mode_t screen_mode = SCREEN_MODE_CLOCK;
static bool is_clock_shown = true;
static int gallery_cat_num = 0; // cat currently selected in the gallery

/* Keyword spotting state */
static bool is_listening = false; // previous hop was fed to the spotter

/* Small control events share the SDK scheduler. Audio has a separate bounded
 * PCM FIFO so slow display work cannot overwrite a buffer being inferred. */
typedef enum { EVENT_TICK, EVENT_PROX, EVENT_GESTURE } event_t;
static volatile uint32_t scheduled_events;
static void schedule_event(event_t event);
static void tick_process(void);
static void prox_process(void);
static void gesture_process(void);

static void dispatch_event(void *data, uint16_t size) {
  (void)size;
  event_t event = *(event_t *)data;
  switch (event) {
  case EVENT_TICK: tick_process(); break;
  case EVENT_PROX: prox_process(); break;
  case EVENT_GESTURE: gesture_process(); break;
  }
  /* Keep the bit set during blocking sensor work: timer arrivals coalesce,
   * instead of continuously replenishing the queue faster than it drains. */
  CRITICAL_REGION_ENTER();
  scheduled_events &= ~(1u << event);
  CRITICAL_REGION_EXIT();
  /* A tick or edge received while its handler ran must not wait for a new
   * interrupt. Gesture polls, in contrast, intentionally coalesce. */
  if (event == EVENT_TICK && tick_pending) { schedule_event(EVENT_TICK); }
  if (event == EVENT_PROX && prox_pending) { schedule_event(EVENT_PROX); }
}

static void schedule_event(event_t event) {
  CRITICAL_REGION_ENTER();
  if (!(scheduled_events & (1u << event))) {
    /* At most three sources, at most one queued/running entry per source. */
    APP_ERROR_CHECK(app_sched_event_put(&event, sizeof(event), dispatch_event));
    scheduled_events |= 1u << event;
  }
  CRITICAL_REGION_EXIT();
}

static void int_pin_handler(nrf_drv_gpiote_pin_t pin,
                           nrf_gpiote_polarity_t action) {
  (void)pin;
  (void)action;
  prox_pending = true;
  schedule_event(EVENT_PROX);
}

static void tick_timer_handler(void *context) {
  (void)context;
  nrf_atomic_u32_add(&tick_pending, 1);
  schedule_event(EVENT_TICK);
}

static void led_timer_handler(void *context) {
  (void)context;
  /* A GPIO-only ISR preserves the 100 ms pulse even during slow I2C work.
   * Deferring this could apply an old timeout to a newly restarted pulse. */
  bsp_board_leds_off();
}

static void gesture_timer_handler(void *context) {
  (void)context;
  schedule_event(EVENT_GESTURE);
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

  nrf_drv_gpiote_in_config_t in_config = GPIOTE_CONFIG_IN_SENSE_HITOLO(false);
  in_config.pull = NRF_GPIO_PIN_PULLUP;

  err_code = nrf_drv_gpiote_in_init(APDS_INT_PIN, &in_config, int_pin_handler);
  APP_ERROR_CHECK(err_code);

  nrf_drv_gpiote_in_event_enable(APDS_INT_PIN, true);
}

static void tick_timer_init(void) {
  APP_ERROR_CHECK(app_timer_create(&m_tick_timer, APP_TIMER_MODE_REPEATED,
                                  tick_timer_handler));
  APP_ERROR_CHECK(app_timer_start(m_tick_timer,
                                 APP_TIMER_TICKS(TICK_INTERVAL_MS), NULL));
  APP_ERROR_CHECK(app_timer_create(&m_gesture_timer, APP_TIMER_MODE_REPEATED,
                                  gesture_timer_handler));
}

static void led_timer_init(void) {
  APP_ERROR_CHECK(app_timer_create(&m_led_timer, APP_TIMER_MODE_SINGLE_SHOT,
                                  led_timer_handler));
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
      APP_ERROR_CHECK(app_timer_stop(m_gesture_timer));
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
  APP_ERROR_CHECK(app_timer_stop(m_led_timer));
  APP_ERROR_CHECK(app_timer_start(m_led_timer, APP_TIMER_TICKS(LED_ON_MS), NULL));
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
  audio_stream_set_listening(false);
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
  int16_t hop[KWS_HOP];
  bool discontinuity;
  if (!audio_should_listen()) {
    is_listening = false;
    return;
  }
  if (!audio_stream_take(hop, &discontinuity)) {
    return;
  }
  if (!is_listening || discontinuity) {
    kws_reset();
    is_listening = true;
  }

  float dbfs = kws_push_hop(hop);
  wake_word_check(dbfs);
}

/**
 * 1-sec tick: screen timeout and clock redraw.
 * The clock is not redrawn while the screen is off; prox_process() redraws
 * it when the screen wakes up.
 */
static void tick_process(void) {
  uint32_t ticks = nrf_atomic_u32_fetch_store(&tick_pending, 0);
  if (!ticks) {
    return;
  }
  /* Count every elapsed tick, even if display/sensor work delayed dispatch.
   * Preserve the original tick-based timeout policy (>3 and >=5). */
  while (ticks--) {
    clock_sec = (clock_sec + 1) % SECONDS_PER_DAY;
    if (idle_sec < IDLE_COUNT_MAX) { idle_sec++; }
    if (is_gesture_mode && gesture_idle_sec < IDLE_COUNT_MAX) {
      gesture_idle_sec++;
    }
  }
  if (idle_sec >= SCREEN_TIMEOUT_SEC) {
    if (oled_is_display_on()) { oled_display_off(); }
    screen_mode = SCREEN_MODE_CLOCK;
    is_clock_shown = true;
  }
  if (is_clock_shown && oled_is_display_on()) {
    if (oled_show_clock(clock_sec) != NRF_SUCCESS) {
      NRF_LOG_INFO("oled_show_clock failed!");
    }
  }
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
  audio_stream_set_listening(false);
  if (!apds_switch_to_gesture()) {
    NRF_LOG_INFO("Switching to gesture mode failed!");
  } else {
    is_gesture_mode = true;
    gesture_idle_sec = 0;
    APP_ERROR_CHECK(app_timer_start(m_gesture_timer,
                                   APP_TIMER_TICKS(GESTURE_POLL_MS), NULL));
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

static void time_sync_process(void) {
  uint32_t t = update_clock();
  if (t != UINT32_MAX) {
    clock_sec = (int)t;
  }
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

  APP_SCHED_INIT(sizeof(event_t), 8);
  APP_ERROR_CHECK(app_timer_init());
  APP_ERROR_CHECK(nrf_pwr_mgmt_init());
  watch_wait_init();
  ble_stack_init();

  apds_init();
  oled_init();
  bsp_board_init(BSP_INIT_LEDS);

  int_pin_init();
  tick_timer_init();
  led_timer_init();
  kws_init();
  audio_stream_init();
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
    app_sched_execute();
    time_sync_process();
    audio_stream_set_listening(audio_should_listen());
    audio_stream_process_power();
    audio_process();
    audio_stream_set_listening(audio_should_listen());
    audio_stream_process_power();
    if (!NRF_LOG_PROCESS() && !audio_stream_pending() && !scheduled_events) {
      nrf_pwr_mgmt_run();
    }
  }
}
