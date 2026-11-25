#include "watch_wait.h"
#include "app_error.h"
#include "app_timer.h"
#include "nrf_pwr_mgmt.h"

APP_TIMER_DEF(m_wait_timer);
static volatile bool m_wait_done;

static void wait_done(void *context) {
  (void)context;
  m_wait_done = true;
}

void watch_wait_init(void) {
  APP_ERROR_CHECK(app_timer_create(&m_wait_timer, APP_TIMER_MODE_SINGLE_SHOT,
                                  wait_done));
}

void watch_wait_ms(uint32_t ms) {
  if (ms == 0) {
    return;
  }
  /* app_timer callbacks stay in IRQ context. Never dispatch application work
   * here: the sensor transaction and its stack buffers must not be re-entered. */
  m_wait_done = false;
  APP_ERROR_CHECK(app_timer_start(m_wait_timer, APP_TIMER_TICKS(ms), NULL));
  while (!m_wait_done) {
    nrf_pwr_mgmt_run();
  }
}
