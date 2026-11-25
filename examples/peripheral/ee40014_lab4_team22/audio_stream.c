#include "audio_stream.h"

#include <string.h>

#ifndef AUDIO_STREAM_HOST_TEST
#include "app_error.h"
#include "app_timer.h"
#include "app_util_platform.h"
#include "boards.h"
#include "nrf_soc.h"
#include "nrfx_pdm.h"
#endif

#define AUDIO_QUEUE_CAPACITY 8U
#define PDM_STARTUP_DISCARD_HOPS 10U
#define POWER_RETRY_MS 5U

APP_TIMER_DEF(m_power_retry_timer);

typedef enum {
  AUDIO_POWER_OFF,
  AUDIO_POWER_WAIT_HFCLK,
  AUDIO_POWER_RUNNING,
  AUDIO_POWER_STOPPING,
} audio_power_state_t;

typedef struct {
  int16_t samples[KWS_HOP];
  bool discontinuity;
} audio_hop_t;

static int16_t m_dma_buffers[2][KWS_HOP];
static volatile bool m_dma_owned[2];

static audio_hop_t m_queue[AUDIO_QUEUE_CAPACITY];
static volatile uint8_t m_queue_head;
static volatile uint8_t m_queue_tail;
static volatile bool m_gap_pending = true;

static volatile bool m_listening;
static volatile bool m_pdm_started;
static volatile bool m_power_retry_due;
static volatile bool m_power_retry_armed;
static volatile audio_power_state_t m_power_state = AUDIO_POWER_OFF;
static uint8_t m_startup_hops;
static audio_stream_stats_t m_stats;

static void power_retry_handler(void *context) {
  (void)context;
  m_power_retry_armed = false;
  m_power_retry_due = true;
}

static void power_retry_schedule(void) {
  if (!m_power_retry_armed) {
    /* Publish ownership before arming so an unusually late call cannot race
     * with the timeout callback and overwrite its false value. */
    m_power_retry_armed = true;
    APP_ERROR_CHECK(app_timer_start(m_power_retry_timer,
                                    APP_TIMER_TICKS(POWER_RETRY_MS), NULL));
  }
}

static void power_retry_cancel(void) {
  if (m_power_retry_armed) {
    APP_ERROR_CHECK(app_timer_stop(m_power_retry_timer));
    m_power_retry_armed = false;
  }
  m_power_retry_due = false;
}

static uint8_t queue_count(void) {
  return (uint8_t)(m_queue_head - m_queue_tail);
}

static int dma_index(int16_t const *buffer) {
  for (int i = 0; i < 2; ++i) {
    if (buffer == m_dma_buffers[i]) {
      return i;
    }
  }
  return -1;
}

static void queue_clear(void) {
  m_queue_tail = m_queue_head;
  m_gap_pending = true;
}

static void queue_push(int16_t const *samples) {
  if (queue_count() >= AUDIO_QUEUE_CAPACITY) {
    ++m_stats.dropped_hops;
    m_gap_pending = true;
    return;
  }

  audio_hop_t *hop = &m_queue[m_queue_head % AUDIO_QUEUE_CAPACITY];
  memcpy(hop->samples, samples, sizeof(hop->samples));
  hop->discontinuity = m_gap_pending;
  m_gap_pending = false;
  __DMB();
  ++m_queue_head;
}

static void submit_free_dma_buffer(void) {
  for (int i = 0; i < 2; ++i) {
    if (!m_dma_owned[i]) {
      m_dma_owned[i] = true;
      nrfx_err_t err = nrfx_pdm_buffer_set(m_dma_buffers[i], KWS_HOP);
      if (err != NRFX_SUCCESS) {
        m_dma_owned[i] = false;
      }
      APP_ERROR_CHECK(err);
      return;
    }
  }

  ++m_stats.pdm_errors;
  m_gap_pending = true;
}

static void pdm_handler(nrfx_pdm_evt_t const *const event) {
  if (event->error != NRFX_PDM_NO_ERROR) {
    ++m_stats.pdm_errors;
    m_gap_pending = true;
  }

  if (event->buffer_released != NULL) {
    int index = dma_index(event->buffer_released);
    if (index >= 0) {
      m_dma_owned[index] = false;
    } else {
      ++m_stats.pdm_errors;
      m_gap_pending = true;
    }

    if (m_power_state == AUDIO_POWER_RUNNING && m_listening) {
      if (m_startup_hops < PDM_STARTUP_DISCARD_HOPS) {
        ++m_startup_hops;
      } else {
        queue_push(event->buffer_released);
      }
    }
  }

  if (event->buffer_requested) {
    /* The second request is emitted by STARTED after the driver becomes RUNNING. */
    if (m_dma_owned[0] || m_dma_owned[1]) {
      m_pdm_started = true;
    }
    /* Keep both DMA slots supplied until STARTED makes stop safe. */
    if (m_power_state == AUDIO_POWER_RUNNING) {
      submit_free_dma_buffer();
    }
  }
}

void audio_stream_init(void) {
  nrfx_pdm_config_t config = NRFX_PDM_DEFAULT_CONFIG(MIC_CLK_PIN, MIC_DOUT_PIN);
  APP_ERROR_CHECK(nrfx_pdm_init(&config, pdm_handler));
  APP_ERROR_CHECK(app_timer_create(&m_power_retry_timer, APP_TIMER_MODE_SINGLE_SHOT,
                                   power_retry_handler));

  /* 1.280 MHz / 80 = 16 kHz (MP34DT06J requires at least 1.2 MHz). */
  NRF_PDM->RATIO = PDM_RATIO_RATIO_Ratio80 << PDM_RATIO_RATIO_Pos;

  m_listening = false;
  m_pdm_started = false;
  m_power_retry_due = false;
  m_power_retry_armed = false;
  m_power_state = AUDIO_POWER_OFF;
  m_queue_head = 0;
  m_queue_tail = 0;
  m_gap_pending = true;
  m_startup_hops = 0;
  memset(&m_stats, 0, sizeof(m_stats));
  memset((void *)m_dma_owned, 0, sizeof(m_dma_owned));
}

void audio_stream_set_listening(bool listening) {
  CRITICAL_REGION_ENTER();
  if (m_listening != listening) {
    m_listening = listening;
    queue_clear();
  }
  CRITICAL_REGION_EXIT();
}

void audio_stream_process_power(void) {
  uint32_t running;

  switch (m_power_state) {
  case AUDIO_POWER_OFF:
    if (m_listening) {
      APP_ERROR_CHECK(sd_clock_hfclk_request());
      m_power_state = AUDIO_POWER_WAIT_HFCLK;
      power_retry_schedule();
    }
    break;

  case AUDIO_POWER_WAIT_HFCLK:
    if (!m_listening) {
      power_retry_cancel();
      APP_ERROR_CHECK(sd_clock_hfclk_release());
      m_power_state = AUDIO_POWER_OFF;
      break;
    }
    if (!m_power_retry_due) {
      break;
    }
    m_power_retry_due = false;
    APP_ERROR_CHECK(sd_clock_hfclk_is_running(&running));
    if (running != 0U) {
      power_retry_cancel();
      m_startup_hops = 0;
      m_pdm_started = false;
      m_gap_pending = true;
      m_power_state = AUDIO_POWER_RUNNING;
      APP_ERROR_CHECK(nrfx_pdm_start());
      ++m_stats.starts;
    } else {
      power_retry_schedule();
    }
    break;

  case AUDIO_POWER_RUNNING:
    /* nrfx_pdm_stop() cannot safely stop its internal STARTING state. */
    if (!m_listening && m_pdm_started) {
      m_power_state = AUDIO_POWER_STOPPING;
      APP_ERROR_CHECK(nrfx_pdm_stop());
    }
    break;

  case AUDIO_POWER_STOPPING:
    if (!nrfx_pdm_enable_check() && !m_dma_owned[0] && !m_dma_owned[1]) {
      APP_ERROR_CHECK(sd_clock_hfclk_release());
      m_power_state = AUDIO_POWER_OFF;
      m_pdm_started = false;
      ++m_stats.stops;
      if (m_listening) {
        APP_ERROR_CHECK(sd_clock_hfclk_request());
        m_power_state = AUDIO_POWER_WAIT_HFCLK;
        power_retry_schedule();
      }
    }
    break;
  }
}

bool audio_stream_take(int16_t out[KWS_HOP], bool *discontinuity) {
  if (queue_count() == 0U) {
    return false;
  }

  __DMB();
  audio_hop_t const *hop = &m_queue[m_queue_tail % AUDIO_QUEUE_CAPACITY];
  memcpy(out, hop->samples, sizeof(hop->samples));
  if (discontinuity != NULL) {
    *discontinuity = hop->discontinuity;
  }
  __DMB();
  ++m_queue_tail;
  return true;
}

bool audio_stream_pending(void) { return queue_count() != 0U; }

void audio_stream_stats_get(audio_stream_stats_t *stats) {
  if (stats == NULL) {
    return;
  }

  CRITICAL_REGION_ENTER();
  *stats = m_stats;
  CRITICAL_REGION_EXIT();
}
