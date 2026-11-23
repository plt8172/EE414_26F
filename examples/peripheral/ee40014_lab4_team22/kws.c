/* kws.c - "애기야" keyword spotting: streaming MFCC + int8 Conv1D inference.
 * 노트북(aegiya_kws.ipynb)의 mfcc_frame / infer_int8 / stream_detect와 같은
 * 연산을 같은 순서로 한다. 반올림은 전부 lrintf (round-half-even, numpy
 * np.round와 동일). roundf로 바꾸면 golden과 어긋난다.
 */
#include "kws.h"
#include "arm_math.h"
#include <math.h>
#include <string.h>

/* ---------------- 상태 ---------------- */
static arm_rfft_fast_instance_f32 s_fft;
static float s_frame[KWS_N_FFT];  /* 최근 512샘플 (float, -1..1) */
static float s_fft_in[KWS_N_FFT]; /* rfft가 입력을 덮어써서 따로 둔다 */
static float s_fft_out[KWS_N_FFT];
static int8_t s_ring[KWS_N_FRAMES][KWS_N_MFCC]; /* 특징 링버퍼 */
static uint8_t s_head;    /* 다음에 쓸 줄 = 가장 오래된 줄 */
static uint32_t s_frames; /* push한 프레임 수 */
static uint32_t s_hops;
static int8_t s_in[KWS_IN_LEN]; /* 추론 입력 (링버퍼를 시간순으로 펼친 것) */
#define KWS_MAX3(a, b, c)                                                      \
  ((a) > (b) ? ((a) > (c) ? (a) : (c)) : ((b) > (c) ? (b) : (c)))
static int8_t s_act[2][KWS_MAX3(KWS_T0 * KWS_C0_COUT, KWS_T1 *KWS_C1_COUT,
                                KWS_T2 *KWS_C2_COUT)]; /* 층 출력 핑퐁 */
static uint8_t s_consec;
static uint32_t s_cooldown_until;

void kws_reset(void) {
  memset(s_frame, 0, sizeof s_frame);
  memset(s_ring, 0, sizeof s_ring);
  s_head = 0;
  s_frames = 0;
  s_hops = 0;
  s_consec = 0;
  s_cooldown_until = 0;
}

void kws_init(void) {
  arm_rfft_fast_init_f32(&s_fft, KWS_N_FFT);
  kws_reset();
}

uint32_t kws_hop_count(void) { return s_hops; }
bool kws_ready(void) { return s_frames >= KWS_N_FRAMES; }

/* ---------------- MFCC ---------------- */
void kws_mfcc_frame(const float *frame, float *mfcc) {
  float logmel[KWS_N_MELS];

  for (int i = 0; i < KWS_N_FFT; i++) {
    s_fft_in[i] = frame[i] * kws_hann[i];
  }
  arm_rfft_fast_f32(&s_fft, s_fft_in, s_fft_out, 0);

  /* CMSIS 출력: [0]=Re(DC), [1]=Re(Nyquist), 이후 (Re,Im) of bin 1..N/2-1.
   * 파워를 s_fft_in에 bin 순서(0..N/2)로 다시 쓴다 (257개). */
  float *power = s_fft_in;
  power[0] = s_fft_out[0] * s_fft_out[0];
  power[KWS_N_FFT / 2] = s_fft_out[1] * s_fft_out[1];
  for (int k = 1; k < KWS_N_FFT / 2; k++) {
    float re = s_fft_out[2 * k], im = s_fft_out[2 * k + 1];
    power[k] = re * re + im * im;
  }

  /* 희소 mel 필터: 필터 m은 power[start..start+len-1]만 사용 */
  for (int m = 0; m < KWS_N_MELS; m++) {
    const float *w = &kws_mel_w[kws_mel_off[m]];
    const float *p = &power[kws_mel_start[m]];
    float acc = 0.0f;
    for (int j = 0; j < kws_mel_len[m]; j++) {
      acc += p[j] * w[j];
    }
    logmel[m] = logf(acc + KWS_LOG_EPS);
  }

  /* DCT-II (ortho), 앞 10개 */
  for (int k = 0; k < KWS_N_MFCC; k++) {
    const float *d = &kws_dct[k * KWS_N_MELS];
    float acc = 0.0f;
    for (int m = 0; m < KWS_N_MELS; m++) {
      acc += d[m] * logmel[m];
    }
    mfcc[k] = acc;
  }
}

static inline int8_t sat8(long v) {
  return (int8_t)(v > 127 ? 127 : (v < -128 ? -128 : v));
}

void kws_quantize(const float *mfcc, int8_t *q) {
  for (int k = 0; k < KWS_N_MFCC; k++) {
    float x = (mfcc[k] - kws_feat_mean[k]) / kws_feat_std[k];
    q[k] = sat8(lrintf(x / KWS_IN_SCALE));
  }
}

float kws_push_hop(const int16_t *pcm) {
  /* 프레임 버퍼를 HOP만큼 밀고 새 샘플을 뒤에 붙인다 */
  memmove(s_frame, s_frame + KWS_HOP, (KWS_N_FFT - KWS_HOP) * sizeof(float));
  float *dst = s_frame + (KWS_N_FFT - KWS_HOP);
  float ss = 0.0f;
  for (int i = 0; i < KWS_HOP; i++) {
    float x = (float)pcm[i] / 32768.0f;
    dst[i] = x;
    ss += x * x;
  }

  float mfcc[KWS_N_MFCC];
  kws_mfcc_frame(s_frame, mfcc);
  kws_quantize(mfcc, s_ring[s_head]);
  s_head = (uint8_t)((s_head + 1) % KWS_N_FRAMES);
  s_frames++;
  s_hops++;

  return 10.0f * log10f(ss / KWS_HOP + 1e-12f);
}

/* ---------------- int8 추론 ---------------- */
/* x: (T, cin) int8 -> y: (T_out, cout) int8, ReLU 포함. 반환: T_out */
static int conv1d_int8(const int8_t *x, int T, int k, int s, int cin, int cout,
                       const int8_t *w, const int32_t *b, const float *M,
                       int8_t *y) {
  int T_out = (T - k) / s + 1;
  for (int t = 0; t < T_out; t++) {
    const int8_t *xw = &x[t * s * cin]; /* 창 시작: (t*s, 0) */
    for (int o = 0; o < cout; o++) {
      int32_t acc = b[o];
      for (int j = 0; j < k * cin;
           j++) { /* (j, i)를 한 인덱스로: x[(t*s+j)*cin+i], w[(j*cin+i)*cout+o]
                   */
        acc += (int32_t)xw[j] * (int32_t)w[j * cout + o];
      }
      long v = lrintf((float)acc * M[o]);
      y[t * cout + o] = sat8(v < 0 ? 0 : v); /* ReLU */
    }
  }
  return T_out;
}

void kws_model_run(const int8_t *in, float *logits, kws_trace_t *tr) {
  int T = KWS_N_FRAMES;
  T = conv1d_int8(in, T, KWS_C0_K, KWS_C0_S, KWS_C0_CIN, KWS_C0_COUT, kws_c0_w,
                  kws_c0_b, kws_c0_m, s_act[0]);
  if (tr) {
    memcpy(tr->conv0, s_act[0], (size_t)T * KWS_C0_COUT);
  }
  T = conv1d_int8(s_act[0], T, KWS_C1_K, KWS_C1_S, KWS_C1_CIN, KWS_C1_COUT,
                  kws_c1_w, kws_c1_b, kws_c1_m, s_act[1]);
  if (tr) {
    memcpy(tr->conv1, s_act[1], (size_t)T * KWS_C1_COUT);
  }
  T = conv1d_int8(s_act[1], T, KWS_C2_K, KWS_C2_S, KWS_C2_CIN, KWS_C2_COUT,
                  kws_c2_w, kws_c2_b, kws_c2_m, s_act[0]);
  if (tr) {
    memcpy(tr->conv2, s_act[0], (size_t)T * KWS_C2_COUT);
  }

  /* Global average pooling (같은 스케일 유지) */
  int8_t g[KWS_C2_COUT];
  for (int c = 0; c < KWS_C2_COUT; c++) {
    int32_t sum = 0;
    for (int t = 0; t < T; t++) {
      sum += s_act[0][t * KWS_C2_COUT + c];
    }
    g[c] = sat8(lrintf((float)sum / (float)T));
  }
  if (tr) {
    memcpy(tr->gap, g, sizeof g);
  }

  /* Dense -> float logits */
  for (int o = 0; o < KWS_N_CLASSES; o++) {
    int32_t acc = kws_d_b[o];
    for (int i = 0; i < KWS_C2_COUT; i++) {
      acc += (int32_t)g[i] * (int32_t)kws_d_w[i * KWS_N_CLASSES + o];
    }
    logits[o] = (float)acc * kws_d_scale[o];
  }
}

float kws_infer(float *probs) {
  /* 링버퍼를 가장 오래된 줄부터 펼친다 (s_head가 가장 오래된 줄) */
  for (int r = 0; r < KWS_N_FRAMES; r++) {
    memcpy(&s_in[r * KWS_N_MFCC], s_ring[(s_head + r) % KWS_N_FRAMES],
           KWS_N_MFCC);
  }

  float z[KWS_N_CLASSES], p[KWS_N_CLASSES], mx = -1e30f, sum = 0.0f;
  kws_model_run(s_in, z, NULL);
  for (int i = 0; i < KWS_N_CLASSES; i++) {
    if (z[i] > mx) {
      mx = z[i];
    }
  }
  for (int i = 0; i < KWS_N_CLASSES; i++) {
    p[i] = expf(z[i] - mx);
    sum += p[i];
  }
  for (int i = 0; i < KWS_N_CLASSES; i++) {
    p[i] /= sum;
  }
  if (probs) {
    memcpy(probs, p, sizeof p);
  }
  return p[KWS_WAKE_IDX];
}

/* ---------------- 감지 상태머신 ---------------- */
bool kws_detect(float p_wake) {
  if (s_hops < s_cooldown_until) {
    s_consec = 0;
    return false;
  }
  s_consec = (p_wake >= KWS_THR) ? (uint8_t)(s_consec + 1) : 0;
  if (s_consec >= KWS_CONSEC) {
    s_consec = 0;
    s_cooldown_until = s_hops + KWS_COOLDOWN_HOPS;
    return true;
  }
  return false;
}
