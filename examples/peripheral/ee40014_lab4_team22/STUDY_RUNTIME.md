# Lab4를 이벤트 기반 워치 펌웨어로 바꾸기

완료된 랩을 바탕으로 만든 **제출하지 않는 학습용 구현**이다.
브랜치: `study/lab4-watch-power-runtime`. 기존 BLE CTS·본딩·광고 설정,
시계/로고/반전, 제스처 LED, 고양이 갤러리, 호출어 모델은 유지한다.
SDK 공용 소스는 수정하지 않는다.

Claude의 `Lab4: BLE` 대화는 제출 완료 뒤 “wait와 큐까지 해보고 싶다”는
맥락으로 끝난다. 이 구현은 그 다음 단계인 협력형 런타임이다.

## 무엇이 달라졌나

| 부분 | 원본 | 학습용 구현 |
|---|---|---|
| CPU 유휴 | 루프에서 계속 플래그 검사 | 처리할 일이 없으면 System ON sleep |
| 초/LED 타이머 | TIMER1/TIMER2 | 이미 쓰던 RTC1의 app_timer |
| 제어 이벤트 | 여러 전역 플래그 | app_scheduler 큐, 소스별 중복 병합 |
| 초 누적 | ISR이 애플리케이션 상태 변경 | ISR은 횟수 누적, main이 소비 |
| 오디오 | DMA 완료 포인터 하나 | DMA 버퍼 2개 + 복사된 PCM FIFO 8개 |
| 제스처/갤러리의 음성 | 수집은 계속하고 처리만 생략 | PDM 정지, 앱의 HFCLK 요청 해제 |
| APDS 지연 | CPU busy delay | 기존 지연 길이를 RTC 수면 대기로 보존 |
| OLED 전송 완료 대기 | busy loop | DMA 완료 인터럽트까지 수면 |
| 로그 | 즉시 출력 | main에서 deferred log 처리 |

## 실행 구조

```mermaid
flowchart LR
  RTC[RTC tick / gesture poll] --> Q[app_scheduler: 작은 제어 이벤트]
  GPIO[근접 IRQ] --> Q
  Q --> MAIN[main: 상태와 화면 처리]
  PDM[PDM IRQ / DMA 2개] --> PCM[PCM FIFO 8개]
  PCM --> KWS[main: 한 hop씩 MFCC / CNN]
  KWS --> MAIN
  BLE[SoftDevice / CTS] --> TIME[원자적 최신 시각 mailbox]
  TIME --> MAIN
  MAIN --> IDLE[남은 작업 없으면 nrf_pwr_mgmt_run]
```

스케줄러는 RTOS가 아니다. ISR에서 main으로 일을 넘기는 FIFO이며,
한 handler를 실행하는 동안 다른 main 작업이 선점하지 않는다.
SoftDevice와 PDM 등 인터럽트는 그동안에도 실행된다.

`main.c`의 UI 상태는 main만 변경한다. tick ISR은 횟수를 누적하므로
화면 전송 중 두 번 tick이 와도 한 번으로 뭉개지지 않는다. 같은 종류의
제어 이벤트는 하나만 예약한다. handler 실행 중 들어온 tick/근접 이벤트는
다시 예약하고, 반복적인 제스처 poll은 병합해 큐가 끝없이 늘어나는 것을 막는다.
LED 종료는 짧은 GPIO 전용 ISR에 남겼다. 느린 화면 전송 때문에 100 ms LED
펄스가 길어지거나, 이전 종료 이벤트가 새 펄스를 끄는 것을 피한다.

## 오디오 버퍼와 전력 상태

`audio_stream.c`가 DMA와 큐를 소유한다. ISR은 완료된 320 samples를 FIFO에
복사한 다음 DMA 버퍼를 재사용한다. main은 FIFO에서 자신의 버퍼로 복사한
뒤 MFCC/CNN에 넘기므로 추론 중 DMA가 입력을 덮어쓰지 않는다.

- FIFO 용량: 20 ms × 8 = 160 ms, PCM 저장 공간 약 5 KiB.
- 가득 차면 **새 hop을 버리고** `dropped_hops`를 증가시킨다.
- 다음에 받아들인 hop에 discontinuity를 표시해 KWS를 reset한다.
- 시작/재시작마다 기존 시작 잡음 처리와 같은 10 hop(약 200 ms)을 버린다.
- 제스처/갤러리 진입 시 불필요한 queued audio를 비운다.
- `audio_stream_stats_get()`으로 시작/정지/누락/PDM 오류 횟수를 볼 수 있다.

```mermaid
stateDiagram-v2
  OFF --> WAIT_HFCLK: listening 요청
  WAIT_HFCLK --> RUNNING: SoftDevice HFCLK 준비
  WAIT_HFCLK --> OFF: 요청 취소
  RUNNING --> STOPPING: listening 해제 + STARTED 확인
  STOPPING --> OFF: STOPPED + 모든 DMA 버퍼 반환
```

HFCLK 확인은 5 ms RTC 재시도로 진행한다. STARTING 도중 취소되더라도
드라이버가 STARTED까지 진행하도록 버퍼를 공급하고 그 뒤 정지한다.
정지 중 다시 listening을 요청해도 이전 DMA 소유권 반환을 기다린다.
마이크 전원 핀은 기존처럼 유지한다. 여기서 절약하는 것은 PDM 동작과
앱의 고주파 클록 요청이며, 센서 전원 레일까지 완전히 차단하지는 않는다.

## 기능 유지와 대기 전력의 한계

| 사용자 상태 | 화면 | 음성 수집/인식 |
|---|---|---|
| 시계, 제스처 모드 아님 | 켜짐 | 켜짐 |
| 화면 꺼짐, 제스처 모드 아님 | 꺼짐 | **켜짐** |
| 제스처 모드 | 현재 화면 | 꺼짐 |
| 갤러리 | 켜짐 | 꺼짐 |

화면이 꺼져도 호출어로 갤러리를 열 수 있어야 하므로 System OFF는 사용하지
않는다. `NRF_PWR_MGMT_CONFIG_STANDBY_TIMEOUT_ENABLED`도 0이다.
CPU가 자더라도 마이크·PDM·BLE가 필요하면 해당 하드웨어는 계속 동작한다.
실제 스마트워치의 장시간 배터리 수명을 달성했다고 해석하면 안 된다.

원래 timeout 정책도 유지한다. 화면은 idle tick 5개, 제스처는 idle tick이
3보다 커졌을 때 종료한다. 정확한 활동 시각 기준 5.000초/3.000초 deadline은
아니며, 전역 1초 tick 위상과 작업 지연의 영향을 받는다.
재시작 때의 200 ms 오디오 워밍업은 원본의 계속 켜진 PDM보다 짧은 청취
공백을 추가한다. 전력 절약에 따른 이 차이는 보드에서 확인해야 한다.

## 읽는 순서

1. `main.c`: `dispatch_event`, `schedule_event`, 마지막 main loop.
2. `audio_stream.c`: `pdm_handler`, FIFO, `audio_stream_process_power`.
3. `watch_wait.c`: 동기 API를 유지하면서 CPU만 재우는 방법.
4. `tests/test_main.c`, `tests/test_audio.c`: 상태 전이와 경계 조건.

SDK 구현 근거는 저장소의 `components/libraries/scheduler/app_scheduler.*`,
`components/libraries/pwr_mgmt/nrf_pwr_mgmt.c`,
`components/libraries/timer/app_timer2.c`,
`modules/nrfx/drivers/src/nrfx_pdm.c`에서 직접 확인할 수 있다.
Power manager는 SoftDevice의 이벤트 대기 API와 FPU 예외 상태 정리를 처리한다.
`APP_TIMER_CONFIG_USE_SCHEDULER=0`은 의도적이다. 수면 대기 종료 callback은
main의 scheduler 실행을 기다리지 않고 RTC 인터럽트에서 완료 플래그를 세워야 한다.

## 검증과 보드에서 남은 확인

호스트 테스트는 실제 `main.c`와 `audio_stream.c`를 포함하고 하드웨어 경계만
대체한다. 시계 자정, CTS, 화면/제스처 동작, 지연 tick, 큐 병합, PCM 복사,
초과/순환, HFCLK 대기, 시작 직후 정지와 정지 중 재시작 등을 검사한다.
호스트 테스트는 실제 인터럽트 타이밍·음성 인식률·BLE 연결을 증명하지 않는다.

```sh
make -C examples/peripheral/ee40014_lab4_team22/tests test

'/Applications/SEGGER/SEGGER Embedded Studio 8.30c/bin/emBuild' \
  -config Release -project ee40014_lab4 \
  examples/peripheral/ee40014_lab4_team22/ses/ee40014_lab4.emProject
```

Debug는 위 명령의 `Release`를 `Debug`로 바꾼다. SES에서 여는 프로젝트도
같다. 빌드는 보드에 플래시하지 않는다. 산출물은 `ses/Output/<config>/Exe/`다.

물리 보드에서는 다음을 검증해야 한다.

- 기존 BLE 본딩/재연결/시각 동기화 및 모든 제스처·호출어 동작 비교.
- 10분 이상 반복 조작하며 `dropped_hops`, `pdm_errors`와 재시작 횟수 확인.
- MFCC/CNN 최악 실행 시간과 20 ms hop당 처리 예산 비교.
- screen-off listening / gesture / gallery 각각의 전류와 BLE 연결 유무 비교.
- 디버거·USB 전원·보드 레귤레이터 영향을 분리한 전력 측정.

아직 제품 펌웨어의 완성 단계는 아니다. APDS 전송은 일부 polling이고,
OLED/APDS API는 main을 점유하는 동기 API다. CPU는 대기 중 자지만 다른
main 작업이 진행되지는 않는다. 전송 완료가 오지 않는 I2C 고장에 대한
bounded timeout/버스 복구, watchdog, 전원 레일 관리, fully async 화면·센서
드라이버는 후속 작업이다. FIFO는 일시 지연을 흡수하지만 평균 처리량이
입력 속도보다 느린 문제를 해결하지는 않는다. 전류 절감률은 측정하지 않았다.

검증 기록 (2026-11-26): 두 호스트 테스트 통과, SES 8.30c Debug/Release 빌드
종료 코드 0 및 두 설정의 새 ELF 생성 확인, `git diff --check` 통과.
보드 플래시·전류 측정·실제 음성/제스처/BLE 동작 검증은 수행하지 않았다.
