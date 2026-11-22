/* kws.h - "애기야" keyword spotting on nRF52840 (MFCC + int8 Conv1D)
 *
 * 사용 순서
 *   kws_init();                                  // 부팅 시 1회 (CMSIS FFT 초기화)
 *   매 hop(320샘플)마다:  db = kws_push_hop(pcm);  // MFCC 1프레임 -> 특징 링버퍼
 *   10 hop마다(게이트 열렸을 때): p = kws_infer(probs);
 *                                if (kws_detect(p)) { ...갤러리 모드... }
 *
 * 필요: kws_model.h (노트북 출력), CMSIS-DSP (arm_rfft_fast_f32), ARM_MATH_CM4
 * RAM: 약 9KB (float 프레임/FFT 버퍼 6KB + 링버퍼 490B + 활성값 1.1KB)
 */
#ifndef KWS_H
#define KWS_H

#include <stdint.h>
#include <stdbool.h>
#include "kws_model.h"

#define KWS_IN_LEN      (KWS_N_FRAMES * KWS_N_MFCC)   /* 49 x 10 = 490 */
/* 층별 출력 길이 (padding 없음): 23, 11, 9 */
#define KWS_T0 ((KWS_N_FRAMES - KWS_C0_K) / KWS_C0_S + 1)
#define KWS_T1 ((KWS_T0 - KWS_C1_K) / KWS_C1_S + 1)
#define KWS_T2 ((KWS_T1 - KWS_C2_K) / KWS_C2_S + 1)
#define KWS_STRIDE_HOPS 10      /* 추론 간격: 10 hop = 200 ms */
#define KWS_THR         0.6f    /* wake 확률 임계값 */
#define KWS_CONSEC      2       /* 연속 몇 번 넘어야 감지 */
#define KWS_COOLDOWN_HOPS 50    /* 감지 후 무시 구간: 50 hop = 1 s */

/* 층별 중간값 (golden 비교용). NULL로 넘기면 기록 안 함 */
typedef struct {
    int8_t conv0[KWS_T0 * KWS_C0_COUT];
    int8_t conv1[KWS_T1 * KWS_C1_COUT];
    int8_t conv2[KWS_T2 * KWS_C2_COUT];
    int8_t gap[KWS_C2_COUT];
} kws_trace_t;

void     kws_init(void);                 /* FFT 초기화 + 상태 리셋 */
void     kws_reset(void);                /* 프레임/링버퍼/감지 상태만 리셋 */

/* 새 오디오 320샘플(int16) -> MFCC 1프레임 계산 후 링버퍼에 push.
 * 반환값: 이 320샘플의 RMS [dBFS] (RMS 게이트용) */
float    kws_push_hop(const int16_t *pcm);

uint32_t kws_hop_count(void);            /* 지금까지 push한 hop 수 */
bool     kws_ready(void);                /* 링버퍼가 49프레임 이상 찼는지 */

/* 링버퍼(최근 1초)로 추론. probs[KWS_N_CLASSES]에 softmax 결과(NULL 가능).
 * 반환값: wake 확률 */
float    kws_infer(float *probs);

/* 추론 결과를 넣으면 연속/쿨다운 규칙으로 감지 여부 판정 */
bool     kws_detect(float p_wake);

/* ---- 하위 함수 (golden 테스트, 디버깅용) ---- */
void     kws_mfcc_frame(const float *frame512, float *mfcc10);    /* 정규화 전 MFCC */
void     kws_quantize(const float *mfcc10, int8_t *q10);          /* 정규화 + int8 */
void     kws_model_run(const int8_t *in490, float *logits, kws_trace_t *trace);

#endif
