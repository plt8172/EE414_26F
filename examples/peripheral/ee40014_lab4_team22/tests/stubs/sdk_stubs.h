#ifndef LAB4_TEST_SDK_STUBS_H
#define LAB4_TEST_SDK_STUBS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t ret_code_t;
typedef int nrf_drv_gpiote_pin_t;
typedef int nrf_gpiote_polarity_t;
typedef int nrf_timer_event_t;
typedef struct { int instance; } nrf_drv_timer_t;
typedef struct { int unused; } nrf_drv_timer_config_t;
typedef struct { int pull; } nrf_drv_gpiote_in_config_t;
typedef struct { int unused; } nrfx_pdm_config_t;
typedef uint32_t nrf_atomic_u32_t;
typedef void *app_timer_id_t;
typedef struct {
  int16_t *buffer_released;
  bool buffer_requested;
} nrfx_pdm_evt_t;

#define NRF_SUCCESS 0u
#define APP_IRQ_PRIORITY_HIGH 2
#define NRF_DRV_TIMER_DEFAULT_CONFIG ((nrf_drv_timer_config_t){0})
#define NRF_DRV_TIMER_INSTANCE(n) ((nrf_drv_timer_t){n})
#define GPIOTE_CONFIG_IN_SENSE_HITOLO(x) ((nrf_drv_gpiote_in_config_t){0})
#define NRF_GPIO_PIN_PULLUP 1
#define NRF_TIMER_CC_CHANNEL0 0
#define NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK 0
#define NRF_TIMER_SHORT_COMPARE0_STOP_MASK 0
#define NRF_GPIO_PIN_DIR_OUTPUT 0
#define NRF_GPIO_PIN_INPUT_DISCONNECT 0
#define NRF_GPIO_PIN_NOPULL 0
#define NRF_GPIO_PIN_S0H1 0
#define NRF_GPIO_PIN_NOSENSE 0
#define BSP_INIT_LEDS 0
#define LED_R_IDX 0
#define LED_B_IDX 1
#define LED_G_IDX 2
#define ENV_VDD_PIN 1
#define I2C1_PULLUP_PIN 2
#define MIC_VDD_PIN 3
#define APDS_INT_PIN 4
#define MIC_CLK_PIN 5
#define MIC_DOUT_PIN 6
#define PDM_RATIO_RATIO_Ratio80 0
#define PDM_RATIO_RATIO_Pos 0
#define NRFX_PDM_DEFAULT_CONFIG(a, b) ((nrfx_pdm_config_t){0})
#define STATIC_ASSERT(c, m) _Static_assert(c, m)
#define APP_ERROR_CHECK(x) ((void)(x))
#define APP_TIMER_DEF(name) static app_timer_id_t name
#define APP_TIMER_MODE_REPEATED 1
#define APP_TIMER_MODE_SINGLE_SHOT 0
#define APP_TIMER_TICKS(ms) (ms)
#define CRITICAL_REGION_ENTER() do {} while (0)
#define CRITICAL_REGION_EXIT() do {} while (0)
#define __DMB() do {} while (0)
#define NRF_LOG_INFO(...) ((void)0)
#define NRF_LOG_FLUSH() ((void)0)
#define NRF_LOG_INIT(x) NRF_SUCCESS
#define NRF_LOG_DEFAULT_BACKENDS_INIT() ((void)0)
#define NRF_LOG_PROCESS() false

typedef struct { uint32_t RATIO; } NRF_PDM_Type;
extern NRF_PDM_Type test_pdm_regs;
#define NRF_PDM (&test_pdm_regs)

static inline void nrf_delay_ms(uint32_t ms) { (void)ms; }
static inline void nrf_gpio_pin_set(int pin) { (void)pin; }
static inline void nrf_gpio_cfg(int a, int b, int c, int d, int e, int f) {
  (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
}
static inline ret_code_t nrf_drv_gpiote_init(void) { return NRF_SUCCESS; }
static inline ret_code_t nrf_drv_gpiote_in_init(int a, void *b, void *c) {
  (void)a; (void)b; (void)c; return NRF_SUCCESS;
}
static inline void nrf_drv_gpiote_in_event_enable(int a, bool b) {(void)a;(void)b;}
static inline ret_code_t nrf_drv_timer_init(const nrf_drv_timer_t *a, const void *b, void *c) {(void)a;(void)b;(void)c;return NRF_SUCCESS;}
static inline uint32_t nrf_drv_timer_ms_to_ticks(const nrf_drv_timer_t *a, uint32_t b) {(void)a;return b;}
static inline void nrf_drv_timer_extended_compare(const nrf_drv_timer_t *a,int b,uint32_t c,uint32_t d,bool e){(void)a;(void)b;(void)c;(void)d;(void)e;}
static inline void nrf_drv_timer_enable(const nrf_drv_timer_t *a){(void)a;}
static inline void nrf_drv_timer_disable(const nrf_drv_timer_t *a){(void)a;}
static inline void nrf_drv_timer_clear(const nrf_drv_timer_t *a){(void)a;}
static inline void bsp_board_leds_off(void) {}
static inline void bsp_board_leds_on(void) {}
static inline void bsp_board_led_on(int i) {(void)i;}
static inline void bsp_board_init(int x) {(void)x;}
static inline ret_code_t app_timer_init(void) { return NRF_SUCCESS; }
static inline ret_code_t app_timer_create(app_timer_id_t *id, int mode, void *handler) {(void)mode;(void)handler;*id=(void *)1;return NRF_SUCCESS;}
static inline ret_code_t app_timer_start(app_timer_id_t id, uint32_t ticks, void *context) {(void)id;(void)ticks;(void)context;return NRF_SUCCESS;}
static inline ret_code_t app_timer_stop(app_timer_id_t id) {(void)id;return NRF_SUCCESS;}
static inline uint32_t nrf_atomic_u32_add(nrf_atomic_u32_t *value, uint32_t add) {uint32_t old=*value;*value+=add;return old;}
static inline uint32_t nrf_atomic_u32_fetch_store(nrf_atomic_u32_t *value, uint32_t next) {uint32_t old=*value;*value=next;return old;}
static inline ret_code_t nrfx_pdm_init(const void *a, void *b){(void)a;(void)b;return NRF_SUCCESS;}
static inline ret_code_t nrfx_pdm_start(void){return NRF_SUCCESS;}
static inline ret_code_t nrfx_pdm_buffer_set(int16_t *a,uint16_t b){(void)a;(void)b;return NRF_SUCCESS;}

#endif
