#include <assert.h>
#include <stdio.h>

#define main lab4_firmware_main
#include "../main.c"
#undef main

NRF_PDM_Type test_pdm_regs;

static bool stub_display_on;
static int stub_clock_sec;
static int stub_cat;
static int stub_gesture = GESTURE_NONE;
static bool stub_inverted;
static bool stub_prox_ok = true;
static bool stub_gesture_ok = true;
static uint32_t stub_cts = UINT32_MAX;
static unsigned stub_sched_put_calls;
static event_t stub_sched_event;
static app_sched_event_handler_t stub_sched_handler;
static bool stub_audio_listening;
static bool stub_inject_tick_during_clock_draw;

ret_code_t app_sched_event_put(void const *data, uint16_t size,
                               app_sched_event_handler_t handler) {
  assert(size == sizeof(event_t));
  stub_sched_event = *(event_t const *)data;
  stub_sched_handler = handler;
  ++stub_sched_put_calls;
  return NRF_SUCCESS;
}
void app_sched_execute(void) {
  if (stub_sched_handler != NULL) {
    app_sched_event_handler_t handler = stub_sched_handler;
    stub_sched_handler = NULL;
    handler(&stub_sched_event, sizeof(stub_sched_event));
  }
}

void apds_init(void) {}
void apds_prox_int_clear(void) {}
int apds_read_gesture(void) { return stub_gesture; }
void apds_handle_gesture(void) {}
bool apds_switch_to_gesture(void) { return stub_gesture_ok; }
bool apds_switch_to_prox(void) { return stub_prox_ok; }
void oled_init(void) {}
void oled_display_on(void) { stub_display_on = true; }
void oled_display_off(void) { stub_display_on = false; }
bool oled_is_display_on(void) { return stub_display_on; }
ret_code_t oled_show_logo(void) { return NRF_SUCCESS; }
ret_code_t oled_show_cat(int i) { stub_cat = i; return NRF_SUCCESS; }
ret_code_t oled_show_clock(int sec) {
  stub_clock_sec = sec;
  if (stub_inject_tick_during_clock_draw) {
    stub_inject_tick_during_clock_draw = false;
    tick_timer_handler(NULL);
  }
  return NRF_SUCCESS;
}
ret_code_t oled_set_inverted(bool inverted) { stub_inverted = inverted; return NRF_SUCCESS; }
void ble_stack_init(void) {}
void gap_params_init(void) {}
void gatt_init(void) {}
void db_discovery_init(void) {}
void advertising_init(void) {}
void peer_manager_init(void) {}
void services_init(void) {}
void conn_params_init(void) {}
void advertising_start(bool erase_bonds) { (void)erase_bonds; }
uint32_t update_clock(void) { uint32_t value = stub_cts; stub_cts = UINT32_MAX; return value; }
void kws_init(void) {}
void kws_reset(void) {}
float kws_push_hop(const int16_t *pcm) { (void)pcm; return -100.0f; }
uint32_t kws_hop_count(void) { return 0; }
bool kws_ready(void) { return false; }
float kws_infer(float *probs) { (void)probs; return 0.0f; }
bool kws_detect(float p_wake) { (void)p_wake; return false; }
void audio_stream_init(void) {}
void audio_stream_set_listening(bool listening) { stub_audio_listening = listening; }
void audio_stream_process_power(void) {}
bool audio_stream_take(int16_t out[KWS_HOP], bool *discontinuity) {(void)out;(void)discontinuity;return false;}
bool audio_stream_pending(void) { return false; }
void audio_stream_stats_get(audio_stream_stats_t *stats) {(void)stats;}
void watch_wait_init(void) {}
void watch_wait_ms(uint32_t ms) {(void)ms;}

static void reset_state(void) {
  clock_sec = 0;
  idle_sec = 0;
  gesture_idle_sec = 0;
  tick_pending = 0;
  prox_pending = false;
  scheduled_events = 0;
  is_gesture_mode = false;
  screen_mode = SCREEN_MODE_CLOCK;
  is_clock_shown = true;
  gallery_cat_num = 0;
  is_listening = false;
  stub_display_on = true;
  stub_clock_sec = -1;
  stub_cat = -1;
  stub_gesture = GESTURE_NONE;
  stub_inverted = false;
  stub_prox_ok = true;
  stub_gesture_ok = true;
  stub_cts = UINT32_MAX;
  stub_sched_put_calls = 0;
  stub_sched_handler = NULL;
  stub_audio_listening = false;
  stub_inject_tick_during_clock_draw = false;
}

static void fire_tick(void) {
#ifdef LAB4_RTC_RUNTIME
  tick_timer_handler(NULL);
#else
  tick_timer_handler(0, NULL);
#endif
  tick_process();
}

static void test_clock_wraps_at_midnight(void) {
  reset_state();
  clock_sec = SECONDS_PER_DAY - 1;
  fire_tick();
  assert(clock_sec == 0);
  assert(stub_clock_sec == 0);
}

static void test_delayed_ticks_are_all_counted(void) {
  reset_state();
  for (int i = 0; i < 7; ++i) tick_timer_handler(NULL);
  tick_process();
  assert(clock_sec == 7);
  assert(idle_sec == 7);
  assert(tick_pending == 0);
}

static void test_scheduler_coalesces_same_source(void) {
  reset_state();
  tick_timer_handler(NULL);
  tick_timer_handler(NULL);
  tick_timer_handler(NULL);
  assert(stub_sched_put_calls == 1);
  assert(tick_pending == 3);
  assert(scheduled_events & (1u << EVENT_TICK));
  app_sched_execute();
  assert(clock_sec == 3);
  assert(!(scheduled_events & (1u << EVENT_TICK)));
}

static void test_tick_arriving_during_dispatch_is_requeued(void) {
  reset_state();
  stub_inject_tick_during_clock_draw = true;
  tick_timer_handler(NULL);
  app_sched_execute();
  assert(clock_sec == 1);
  assert(tick_pending == 1);
  assert(stub_sched_put_calls == 2);
  assert(scheduled_events & (1u << EVENT_TICK));
  app_sched_execute();
  assert(clock_sec == 2);
  assert(tick_pending == 0);
}

static void test_screen_times_out_to_clock_mode(void) {
  reset_state();
  screen_mode = SCREEN_MODE_GALLERY;
  for (int i = 0; i < SCREEN_TIMEOUT_SEC; ++i) fire_tick();
  assert(!stub_display_on);
  assert(screen_mode == SCREEN_MODE_CLOCK);
  assert(is_clock_shown);
}

static void test_gesture_mode_expires_after_timeout(void) {
  reset_state();
  is_gesture_mode = true;
  gesture_idle_sec = GESTURE_TIMEOUT_SEC + 1;
  gesture_mode_update(GESTURE_NONE);
  assert(!is_gesture_mode);
}

static void test_proximity_wakes_clock_and_enters_gesture(void) {
  reset_state();
  stub_display_on = false;
  clock_sec = 1234;
  prox_pending = true;
  prox_process();
  assert(stub_display_on);
  assert(stub_clock_sec == 1234);
  assert(is_gesture_mode);
  assert(idle_sec == 0);
}

static void test_clock_gestures_preserve_actions(void) {
  reset_state();
  clock_handle_gesture(GESTURE_UP);
  assert(stub_inverted);
  clock_handle_gesture(GESTURE_DOWN);
  assert(!stub_inverted);
  clock_handle_gesture(GESTURE_LEFT);
  assert(!is_clock_shown);
  clock_sec = 42;
  clock_handle_gesture(GESTURE_RIGHT);
  assert(is_clock_shown && stub_clock_sec == 42);
}

static void test_gallery_gestures_wrap(void) {
  reset_state();
  gallery_handle_gesture(GESTURE_LEFT);
  assert(gallery_cat_num == OLED_CAT_COUNT - 1);
  assert(stub_cat == OLED_CAT_COUNT - 1);
  gallery_handle_gesture(GESTURE_RIGHT);
  assert(gallery_cat_num == 0);
  assert(stub_cat == 0);
}

static void test_audio_listens_with_screen_off(void) {
  reset_state();
  stub_display_on = false;
  assert(audio_should_listen());
  is_gesture_mode = true;
  assert(!audio_should_listen());
  is_gesture_mode = false;
  screen_mode = SCREEN_MODE_GALLERY;
  assert(!audio_should_listen());
}

#ifdef LAB4_RTC_RUNTIME
static void test_cts_updates_clock_once(void) {
  reset_state();
  stub_cts = 3661;
  time_sync_process();
  assert(clock_sec == 3661);
  time_sync_process();
  assert(clock_sec == 3661);
}
#endif

int main(void) {
  test_clock_wraps_at_midnight();
  test_delayed_ticks_are_all_counted();
  test_scheduler_coalesces_same_source();
  test_tick_arriving_during_dispatch_is_requeued();
  test_screen_times_out_to_clock_mode();
  test_gesture_mode_expires_after_timeout();
  test_proximity_wakes_clock_and_enters_gesture();
  test_clock_gestures_preserve_actions();
  test_gallery_gestures_wrap();
  test_audio_listens_with_screen_off();
#ifdef LAB4_RTC_RUNTIME
  test_cts_updates_clock_once();
#endif
  puts("lab4 behavior tests passed");
  return 0;
}
