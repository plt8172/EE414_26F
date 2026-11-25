#ifndef AUDIO_STREAM_H
#define AUDIO_STREAM_H

#include "kws.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint32_t starts;
  uint32_t stops;
  uint32_t dropped_hops;
  uint32_t pdm_errors;
} audio_stream_stats_t;

/** Initialize the PDM driver. Sampling remains off until listening is enabled. */
void audio_stream_init(void);

/** Request or release the microphone stream without blocking for hardware. */
void audio_stream_set_listening(bool listening);

/** Advance the HFCLK/PDM power state machine from main context. */
void audio_stream_process_power(void);

/** Copy the oldest complete hop. discontinuity is true after a pause or drop. */
bool audio_stream_take(int16_t out[KWS_HOP], bool *discontinuity);

/** Return true when at least one complete hop is queued. */
bool audio_stream_pending(void);

void audio_stream_stats_get(audio_stream_stats_t *stats);

#endif
