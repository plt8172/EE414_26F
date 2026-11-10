/**
 * APDS-9960 gesture sensor module
 * reference: $(SDK_ROOT)/examples/peripheral/twi_sensor/
 */

#include "apds_9960.h"
#include "boards.h"

#include "app_error.h"
#include "app_util_platform.h"

#include "nrf_delay.h"
#include "nrf_drv_twi.h"
#include "nrf_log.h"

// APDS-9960 slave address: 0x39
#define APDS_ADDR 0x39U

/**
 * GPULSE register configuration
 * Pulse length: 16us, pulse count: 16
 * GPLEN: 0xA6<7:6> = 2
 * GPULSE: 0xA6<5:0> = 16-1
 * 10 001111 = 0x8F
 */
#define APDS_REG_GPULSE 0xA6U
#define GPULSE_INIT 0x8FU

/**
 * GCONFIG2 register configuration
 * GWTIME: 0xA3<2:0>
 */
#define APDS_REG_GCONFIG2 0xA3U
#define GCONFIG2_INIT 0x02U

/**
 * GCONFIG4 register configuration
 * GMODE: 0xAB<0>
 */
#define APDS_REG_GCONFIG4 0xABU
#define GCONFIG4_INIT 0x01U

/**
 * ENABLE register configuration
 * PON: 0x80<0>
 * PEN: 0x80<2> (proximity enable)
 * PIEN: 0x80<5> (proximity interrupt enable)
 * 0010 0101 = 0x25
 */
#define APDS_REG_ENABLE 0x80U
#define ENABLE_INIT 0x25U
#define ENABLE_GESTURE 0x45U     

/**
 * proximity interrupt clear
 * PICLEAR: 0xE5
 */
#define APDS_REG_PICLEAR 0xE5

/**
 * PERS register configuration
 * PPERS: 0x8C<7:4>
 */
#define APDS_REG_PERS 0x8C
#define PERS_INIT 0x10

/**
 * proximity interrupt threshold values
 * PIHT: 0x8B
 * PILT: 0x89
 */
#define APDS_REG_PIHT 0x8B
#define APDS_REG_PILT 0x89

/* other registers */
#define APDS_REG_GSTATUS 0xAFU
#define APDS_REG_GFLVL 0xAEU
#define APDS_REG_GFIFO 0xFCU // Gesture FIFO Data: 0xFC - 0xFF (U, D, L, R)

/* TWI instance for APDS ID & definition. */
#define TWI_INSTANCE_ID 0
static const nrf_drv_twi_t m_twi = NRF_DRV_TWI_INSTANCE(TWI_INSTANCE_ID);

bool _gestureEnabled = false;
bool _gestureIn = false;
int _gestureDirectionX = 0;
int _gestureDirectionY = 0;
int _gestureDirInX = 0;
int _gestureDirInY = 0;
int _gestureSensitivity =
    30; // You may change the sensitivity for better use of gesture sensing.
int _detectedGesture = GESTURE_NONE;

/**
 * I2C initialization.
 */
static void twi_init(void) {
  ret_code_t err_code;

  const nrf_drv_twi_config_t twi_apds_config = {
      .scl = ARDUINO_SCL1_PIN,
      .sda = ARDUINO_SDA1_PIN,
      .frequency = NRF_DRV_TWI_FREQ_100K,
      .interrupt_priority = APP_IRQ_PRIORITY_HIGH,
      .clear_bus_init = false};

  err_code = nrf_drv_twi_init(&m_twi, &twi_apds_config, NULL, NULL);
  APP_ERROR_CHECK(err_code);

  nrf_drv_twi_enable(&m_twi);

  // To secure correct signal levels on the pins used by the TWI master when the
  // system is in OFF mode, and when the TWI master is disabled, SDA and SCL
  // pins must be configured in the GPIO peripheral as follows: SCL as specified
  // in PSEL.SCL: Input H0D1 SDA as specified in PSEL.SDA: Input H0D1
  nrf_gpio_cfg(ARDUINO_SDA1_PIN, NRF_GPIO_PIN_DIR_INPUT,
               NRF_GPIO_PIN_INPUT_CONNECT, NRF_GPIO_PIN_PULLUP,
               NRF_GPIO_PIN_H0D1, NRF_GPIO_PIN_NOSENSE);
  nrf_gpio_cfg(ARDUINO_SCL1_PIN, NRF_GPIO_PIN_DIR_INPUT,
               NRF_GPIO_PIN_INPUT_CONNECT, NRF_GPIO_PIN_PULLUP,
               NRF_GPIO_PIN_H0D1, NRF_GPIO_PIN_NOSENSE);
}

void prox_int_clr(void) {
  ret_code_t err_code;

  uint8_t reg[1] = {APDS_REG_PICLEAR};
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, 1, false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);
}

/**
 * Function for initializing APDS-9960 registers,
 * including Gesture Pulse Count and Length Register
 * and Gesture Configuration Four Register (0xAB)
 */
void apds9960_init(void) {
  twi_init();

  ret_code_t err_code;

  /* Step 1: setting pulse count and length */
  uint8_t reg[2] = {APDS_REG_GPULSE, GPULSE_INIT};
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);

  /* Step 2: gesture interrupt enable & gesture mode */
  /*
  reg[0] = APDS_REG_GCONFIG4;
  reg[1] = GCONFIG4_INIT;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);
  */
  // gien과 gesture mode는 일단 비활성화
  // 1. gesture 는 interrupt 핀을 쓰지 않으므로 굳이 필요없음
  // 2. gesture mode를 켜면 gesture 만 작동함

  /* Step 3: gesture wait time config */
  reg[0] = APDS_REG_GCONFIG2;
  reg[1] = GCONFIG2_INIT;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);

  /* Step 4: proximity configuration & interrup clear */
  reg[0] = APDS_REG_PILT;
  reg[1] = 0;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);

  reg[0] = APDS_REG_PIHT;
  reg[1] = 50;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);

  reg[0] = APDS_REG_PERS;
  reg[1] = PERS_INIT;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);

  prox_int_clr();

  /* Step 5: sensor power on & proximity enable */
  reg[0] = APDS_REG_ENABLE;
  reg[1] = ENABLE_INIT;
  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  APP_ERROR_CHECK(err_code);
  nrf_delay_ms(10);
}

/******************************************************************************/
/******************** Helper functions for gesture sensing ********************/
static bool getGSTATUS(uint8_t *r) {
  ret_code_t err_code;
  uint8_t reg = APDS_REG_GSTATUS;

  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  return true;
}

static bool getGFLVL(uint8_t *r) {
  ret_code_t err_code;
  uint8_t reg = APDS_REG_GFLVL;

  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  return true;
}

static bool getENABLE(uint8_t *r) {
  ret_code_t err_code;
  uint8_t reg = APDS_REG_ENABLE;

  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  return true;
}

static bool setENABLE(uint8_t r) {
  ret_code_t err_code;
  uint8_t reg[2] = {APDS_REG_ENABLE, r};

  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  return true;
}

static bool readGFIFO(uint8_t *buf, uint8_t len) {
  ret_code_t err_code;
  uint8_t reg = APDS_REG_GFIFO;

  err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, buf, len);
  if (err_code != NRF_SUCCESS)
    return false;
  nrf_delay_ms(10);

  return true;
}

static int gestureFIFOAvailable(void) {
  uint8_t r;
  nrf_delay_ms(5);

  if (!getGSTATUS(&r))
    return -1;
  nrf_delay_ms(5);

  if ((r & 0x01U) == 0)
    return -2; // GVALID(Gesture FIFO Data): GSTATUS<0>.
  nrf_delay_ms(5);

  if (!getGFLVL(&r))
    return -3;
  nrf_delay_ms(5);

  return r;
}
/******************** Helper functions for gesture sensing ********************/
/******************************************************************************/

bool enableGesture(void) {
  if (_gestureEnabled)
    return true;

  uint8_t r;
  nrf_delay_ms(10);

  if (!getENABLE(&r))
    return false;
  nrf_delay_ms(10);

  if ((r & 0x40) != 0) { // gesture enable: 0x80<6>
    _gestureEnabled = true;
    return true;
  }
  nrf_delay_ms(10);

  r |= 0x40; // gesture enable: 0x80<6>
  nrf_delay_ms(10);

  bool res = setENABLE(r);
  nrf_delay_ms(10);

  _gestureEnabled = res;
  nrf_delay_ms(10);

  return res;
}

int readGesture(void) {
  int gesture = _detectedGesture;
  _detectedGesture = GESTURE_NONE;
  return gesture;
}

int handleGesture(void) {
  // You may change the threshold for better use of gesture sensing
  const int gestureThreshold = 30;
  nrf_delay_ms(10);

  int available = gestureFIFOAvailable();
  if (available <= 0 || available > 32)
    return 0;

  uint8_t fifo_data[32 * 4]; // 4 bytes * 4 registers (u, d, l, r)
  if (!readGFIFO(fifo_data, available * 4))
    return 0;
  nrf_delay_ms(10);

  for (int i = 0; i + 3 < available * 4; i += 4) {
    uint8_t u, d, l, r;
    u = fifo_data[i];
    d = fifo_data[i + 1];
    l = fifo_data[i + 2];
    r = fifo_data[i + 3];
    // NRF_LOG_INFO("%x,%x,%x,%x",u,d,l,r);

    if ((u < gestureThreshold) && (d < gestureThreshold) &&
        (l < gestureThreshold) && (r < gestureThreshold)) {
      _gestureIn = true;
      if (_gestureDirInX != 0 || _gestureDirInY != 0) {
        int totalX = _gestureDirInX - _gestureDirectionX;
        int totalY = _gestureDirInY - _gestureDirectionY;
        // NRF_LOG_INFO("OUT %d, %d",totalX,totalY);

        if (totalX < -_gestureSensitivity) {
          _detectedGesture = GESTURE_LEFT;
        }
        if (totalX > _gestureSensitivity) {
          _detectedGesture = GESTURE_RIGHT;
        }

        if (totalY < -_gestureSensitivity) {
          _detectedGesture = GESTURE_DOWN;
        }
        if (totalY > _gestureSensitivity) {
          _detectedGesture = GESTURE_UP;
        }

        _gestureDirectionX = 0;
        _gestureDirectionY = 0;
        _gestureDirInX = 0;
        _gestureDirInY = 0;
      }
      continue;
    }

    _gestureDirectionX = r - l;
    _gestureDirectionY = u - d;
    if (_gestureIn) {
      _gestureIn = false;
      _gestureDirInX = _gestureDirectionX;
      _gestureDirInY = _gestureDirectionY;
    }
  }

  return 0;
}

bool apds_switch_to_gesture(void) {
  if (!setENABLE(ENABLE_GESTURE)) return false;
  _gestureEnabled = true;
  _gestureIn = true;
  _gestureDirectionX = 0;
  _gestureDirectionY = 0;
  _gestureDirInX = 0;
  _gestureDirInY = 0;
  _detectedGesture = GESTURE_NONE;
  return true;
}

bool apds_switch_to_prox(void) {
  _gestureIn = false;
  _gestureDirectionX = 0;
  _gestureDirectionY = 0;
  _gestureDirInX = 0;
  _gestureDirInY = 0;
  prox_int_clr();
  if (!setENABLE(ENABLE_INIT)) {
    return false;
  }
  _gestureEnabled = false;
  return true;
}
