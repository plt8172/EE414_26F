#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define AUDIO_STREAM_HOST_TEST

#include "../kws.h"

typedef int nrfx_err_t;
#define NRFX_SUCCESS 0

typedef enum { NRFX_PDM_NO_ERROR, NRFX_PDM_ERROR_OVERFLOW } nrfx_pdm_error_t;
typedef struct {
  bool buffer_requested;
  int16_t *buffer_released;
  nrfx_pdm_error_t error;
} nrfx_pdm_evt_t;
typedef struct {
  int unused;
} nrfx_pdm_config_t;

typedef void (*app_timer_timeout_handler_t)(void *context);
typedef app_timer_timeout_handler_t app_timer_id_t;
#define APP_TIMER_DEF(timer) static app_timer_id_t timer
#define APP_TIMER_MODE_SINGLE_SHOT 0
#define APP_TIMER_TICKS(milliseconds) (milliseconds)

#define MIC_CLK_PIN 1
#define MIC_DOUT_PIN 2
#define NRFX_PDM_DEFAULT_CONFIG(clk, dout) ((nrfx_pdm_config_t){0})
#define PDM_RATIO_RATIO_Ratio80 80U
#define PDM_RATIO_RATIO_Pos 0U

typedef struct {
  uint32_t RATIO;
} mock_pdm_regs_t;
static mock_pdm_regs_t mock_pdm_regs;
#define NRF_PDM (&mock_pdm_regs)

#define __DMB() ((void)0)
#define CRITICAL_REGION_ENTER() ((void)0)
#define CRITICAL_REGION_EXIT() ((void)0)
#define APP_ERROR_CHECK(code)                                                   \
  do {                                                                          \
    if ((code) != 0) {                                                          \
      abort();                                                                  \
    }                                                                           \
  } while (0)

static bool mock_hfclk;
static bool mock_pdm_enabled;
static bool mock_timer_armed;
static app_timer_timeout_handler_t mock_timer_handler;
static unsigned mock_hfclk_requests;
static unsigned mock_hfclk_releases;
static unsigned mock_pdm_starts;
static unsigned mock_pdm_stops;

static nrfx_err_t nrfx_pdm_init(
    nrfx_pdm_config_t const *config,
    void (*handler)(nrfx_pdm_evt_t const *const event)) {
  (void)config;
  (void)handler;
  return NRFX_SUCCESS;
}
static nrfx_err_t nrfx_pdm_buffer_set(int16_t *buffer, uint16_t length) {
  (void)buffer;
  assert(length == KWS_HOP);
  return NRFX_SUCCESS;
}
static nrfx_err_t nrfx_pdm_start(void) {
  ++mock_pdm_starts;
  mock_pdm_enabled = true;
  return NRFX_SUCCESS;
}
static nrfx_err_t nrfx_pdm_stop(void) {
  ++mock_pdm_stops;
  return NRFX_SUCCESS;
}
static bool nrfx_pdm_enable_check(void) { return mock_pdm_enabled; }
static uint32_t sd_clock_hfclk_request(void) {
  ++mock_hfclk_requests;
  return 0;
}
static uint32_t sd_clock_hfclk_release(void) {
  ++mock_hfclk_releases;
  return 0;
}
static uint32_t sd_clock_hfclk_is_running(uint32_t *running) {
  *running = mock_hfclk;
  return 0;
}
static uint32_t app_timer_create(app_timer_id_t *timer, int mode,
                                 app_timer_timeout_handler_t handler) {
  (void)mode;
  *timer = handler;
  mock_timer_handler = handler;
  return 0;
}
static uint32_t app_timer_start(app_timer_id_t timer, uint32_t ticks,
                                void *context) {
  (void)timer;
  (void)ticks;
  (void)context;
  mock_timer_armed = true;
  return 0;
}
static uint32_t app_timer_stop(app_timer_id_t timer) {
  (void)timer;
  mock_timer_armed = false;
  return 0;
}

#include "../audio_stream.c"

static void timer_fire(void) {
  assert(mock_timer_armed);
  mock_timer_armed = false;
  mock_timer_handler(NULL);
}

static void emit(int16_t *released, bool requested) {
  nrfx_pdm_evt_t event = {
      .buffer_requested = requested,
      .buffer_released = released,
      .error = NRFX_PDM_NO_ERROR,
  };
  pdm_handler(&event);
}

static int16_t *owned_buffer(void) {
  for (int i = 0; i < 2; ++i) {
    if (m_dma_owned[i]) {
      return m_dma_buffers[i];
    }
  }
  assert(false);
  return NULL;
}

static void fill_and_release(int16_t value) {
  int16_t *buffer = owned_buffer();
  for (int i = 0; i < KWS_HOP; ++i) {
    buffer[i] = value;
  }
  emit(buffer, true);
}

static void start_stream(void) {
  audio_stream_set_listening(true);
  audio_stream_process_power();
  assert(mock_timer_armed);
  timer_fire();
  audio_stream_process_power();
  assert(mock_pdm_starts > 0);
  emit(NULL, true);
  emit(NULL, true);
  assert(m_pdm_started);
  assert(m_dma_owned[0] && m_dma_owned[1]);
}

static void complete_stop(void) {
  emit(m_dma_buffers[0], false);
  emit(m_dma_buffers[1], false);
  mock_pdm_enabled = false;
  audio_stream_process_power();
}

int main(void) {
  int16_t output[KWS_HOP];
  bool gap = false;

  audio_stream_init();
  assert(!audio_stream_pending());

  audio_stream_set_listening(true);
  audio_stream_process_power();
  assert(mock_hfclk_requests == 1);
  timer_fire();
  audio_stream_process_power();
  assert(mock_pdm_starts == 0);
  assert(mock_timer_armed);

  mock_hfclk = true;
  timer_fire();
  audio_stream_process_power();
  assert(mock_pdm_starts == 1);

  /* Turn off before STARTED: DMA still starts, then stopping becomes safe. */
  audio_stream_set_listening(false);
  emit(NULL, true);
  emit(NULL, true);
  assert(m_dma_owned[0] && m_dma_owned[1]);
  audio_stream_process_power();
  assert(mock_pdm_stops == 1);

  /* A quick re-enable while STOPPING completes the old stop, then restarts. */
  audio_stream_set_listening(true);
  complete_stop();
  assert(mock_hfclk_releases == 1);
  start_stream();

  for (int i = 0; i < 10; ++i) {
    fill_and_release((int16_t)i);
  }
  assert(!audio_stream_pending());

  fill_and_release(42);
  assert(audio_stream_take(output, &gap));
  assert(gap);
  for (int i = 0; i < KWS_HOP; ++i) {
    assert(output[i] == 42);
  }

  for (int i = 0; i < 9; ++i) {
    fill_and_release((int16_t)(50 + i));
  }
  assert(m_stats.dropped_hops == 1);
  for (int i = 0; i < 8; ++i) {
    assert(audio_stream_take(output, &gap));
    assert(!gap);
    assert(output[0] == 50 + i);
  }
  fill_and_release(70);
  assert(audio_stream_take(output, &gap));
  assert(gap);

  /* Unsigned producer/consumer counters remain correct across wrap. */
  m_queue_head = UINT8_MAX - 1U;
  m_queue_tail = UINT8_MAX - 1U;
  fill_and_release(80);
  fill_and_release(81);
  assert(audio_stream_take(output, &gap) && output[0] == 80);
  assert(audio_stream_take(output, &gap) && output[0] == 81);

  audio_stream_set_listening(false);
  audio_stream_process_power();
  assert(mock_pdm_stops == 2);
  complete_stop();

  audio_stream_stats_t stats;
  audio_stream_stats_get(&stats);
  assert(stats.starts == 2);
  assert(stats.stops == 2);
  assert(stats.dropped_hops == 1);
  assert(stats.pdm_errors == 0);

  puts("test_audio: PASS");
  return 0;
}
