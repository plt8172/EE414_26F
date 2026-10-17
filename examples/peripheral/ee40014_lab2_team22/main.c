/**
 * source code for KAIST EE40014 lab2, 2026 Fall
 * based on twi_sensor example main.c from Nordic SDK
 */

#include <stdio.h>
#include "boards.h"
#include "app_util_platform.h"
#include "app_error.h"
#include "nrf_drv_twi.h"
#include "nrf_delay.h"
#include "nrf_twi_mngr.h"

#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"


// APDS-9960 slave address: 0x39
#define APDS_ADDR           0x39U

// SSD1306 slave address: 0x3C
#define OLED_ADDR           0x3CU

/**
 * GPULSE register configuration
 * Pulse length: 16us, pulse count: 16
 * GPLEN: 0xA6<7:6> = 2
 * GPULSE: 0xA6<5:0> = 16-1
 * 10 001111 = 0x8F
 */
#define APDS_REG_GPULSE     0xA6U
#define GPULSE_INIT         0x8FU

/**
 * GCONFIG2 register configuration
 * GWTIME: 0xA3<2:0>
 */
#define APDS_REG_GCONFIG2   0xA3U
#define GCONFIG2_INIT       0x02U

/**
 * GCONFIG4 register configuration
 * GIEN: 0xAB<1>
 * GMODE: 0xAB<0>
 */
#define APDS_REG_GCONFIG4   0xABU
#define GCONFIG4_INIT       0x03U

/**
 * ENABLE register configuration
 * PON: 0x80<0>
 */
#define APDS_REG_ENABLE     0x80U
#define ENABLE_PON          0x01U

/* other registers */
#define APDS_REG_GSTATUS    0xAFU
#define APDS_REG_GFLVL      0xAEU
#define APDS_REG_GFIFO      0xFCU // Gesture FIFO Data: 0xFC - 0xFF (U, D, L, R)

/* Control byte type for OLED transaction. */
#define OLED_CTRL_CMD       0x00U
#define OLED_CTRL_DATA      0x40U

/* Maximum byte for one OLED transaction. */
#define OLED_MAX_TRANSFER_BYTE  128

/* TWI instance for APDS ID & definition. */
#define TWI_INSTANCE_ID     0
static const nrf_drv_twi_t m_twi = NRF_DRV_TWI_INSTANCE(TWI_INSTANCE_ID);

/* TWI instance for OLED ID & definition. */
#define OLED_INSTANCE_ID    1
#define OLED_QUEUE_SIZE     5 // Max capacity of OLED transaction queue.
NRF_TWI_MNGR_DEF(m_oled, OLED_QUEUE_SIZE, OLED_INSTANCE_ID); // Macro definition for OLED twi manager.


/* Prototypes */
enum {
  GESTURE_NONE = -1,
  GESTURE_UP = 0,
  GESTURE_DOWN = 1,
  GESTURE_LEFT = 2,
  GESTURE_RIGHT = 3
};

bool _gestureEnabled = false;
bool _gestureIn = false;
int _gestureDirectionX = 0;
int _gestureDirectionY = 0;
int _gestureDirInX = 0;
int _gestureDirInY = 0;
int _gestureSensitivity = 30; // You may change the sensitivity for better use of gesture sensing.
int _detectedGesture = GESTURE_NONE;


/**
 * Function for initializing APDS-9960 registers, 
 * including Gesture Pulse Count and Length Register
 * and Gesture Configuration Four Register (0xAB)
 */
void APDS_init(void)
{
    ret_code_t err_code;

    /* Step 1: setting pulse count and length */
    uint8_t reg[2] = {APDS_REG_GPULSE, GPULSE_INIT};
    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
    APP_ERROR_CHECK(err_code);
    nrf_delay_ms(10);

    /* Step 2: gesture interrupt enable & gesture mode */
    reg[0] = APDS_REG_GCONFIG4;
    reg[1] = GCONFIG4_INIT;
    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
    APP_ERROR_CHECK(err_code);
    nrf_delay_ms(10);

    // extra: wait time config
    reg[0] = APDS_REG_GCONFIG2;
    reg[1] = GCONFIG2_INIT;
    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
    APP_ERROR_CHECK(err_code);
    nrf_delay_ms(10);

    /* Step 3: sensor power on */
    reg[0] = APDS_REG_ENABLE;
    reg[1] = ENABLE_PON;
    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
    APP_ERROR_CHECK(err_code);
    nrf_delay_ms(10);
}


void pullup_init (void)
{
    // Pullup resistor initialization
    nrf_gpio_pin_set(PIN_VDD_ENV);
    nrf_gpio_pin_set(PIN_R_PULLUP);
    // Power up and wait for voltage to rise
    nrf_gpio_cfg(
        PIN_VDD_ENV,
        NRF_GPIO_PIN_DIR_OUTPUT,
        NRF_GPIO_PIN_INPUT_DISCONNECT,
        NRF_GPIO_PIN_NOPULL,
        NRF_GPIO_PIN_S0H1,
        NRF_GPIO_PIN_NOSENSE
    );
    nrf_gpio_cfg(
        PIN_R_PULLUP,
        NRF_GPIO_PIN_DIR_OUTPUT,
        NRF_GPIO_PIN_INPUT_DISCONNECT,
        NRF_GPIO_PIN_NOPULL,
        NRF_GPIO_PIN_S0H1,
        NRF_GPIO_PIN_NOSENSE
    );
    nrf_delay_ms(4);
}

/* Initialization function for OLED transaction. */
void OLED_init()
{
  ret_code_t err_code;

  const nrf_drv_twi_config_t twi_oled_config = {
     .scl                = OLED_SCL_PIN,
     .sda                = OLED_SDA_PIN,
     .frequency          = NRF_DRV_TWI_FREQ_100K,
     .interrupt_priority = APP_IRQ_PRIORITY_HIGH,
     .clear_bus_init     = false
  };

  err_code = nrf_twi_mngr_init(&m_oled, &twi_oled_config);
  APP_ERROR_CHECK(err_code);

}

/* Write function for OLED transaction. */
ret_code_t OLED_write(const uint8_t* data, uint8_t len, uint8_t ctrl_type) {
  if (len > OLED_MAX_TRANSFER_BYTE) return NRF_ERROR_INVALID_LENGTH; // Prevent over-length transferring
  uint8_t buf[OLED_MAX_TRANSFER_BYTE + 1];
  buf[0] = ctrl_type;
  memcpy(&buf[1], data, len);
  nrf_twi_mngr_transfer_t xfer = NRF_TWI_MNGR_WRITE(OLED_ADDR, buf, len + 1, 0); // Struct for transfer information
  return nrf_twi_mngr_perform(&m_oled, NULL, &xfer, 1, NULL);
}

/* Clearing OLED display with zero. */
ret_code_t OLED_clear() {
  const uint8_t addr_cmd[] = {0x21, 0x00, 0x7F, 0x22, 0x00, 0x07}; // Designating the range of clearing
  ret_code_t err_code = OLED_write(addr_cmd, sizeof(addr_cmd), OLED_CTRL_CMD);
  if (err_code != NRF_SUCCESS) return err_code;
  uint8_t dummy[OLED_MAX_TRANSFER_BYTE] = {0};
  for (int i = 0; i < 8; i++) {
    err_code = OLED_write(dummy, OLED_MAX_TRANSFER_BYTE, OLED_CTRL_DATA);
    if (err_code != NRF_SUCCESS) return err_code;
  }
  return err_code;
}

/* Initializing OLED display. */
ret_code_t OLED_display_init()
{
  static const uint8_t oled_init_cmd[] = {
      0xAE, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0xA1, 
      0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xA4, 0xA6, 
      0xD5, 0x80, 0x8D, 0x14, 0x20, 0x00, 0xAF
  }; // Array for initializing display

  ret_code_t err_code = OLED_write(oled_init_cmd, sizeof(oled_init_cmd), OLED_CTRL_CMD);
  return err_code;
}


/***********************************************************************/
/******************** Functions for gesture sensing ********************/
bool getGSTATUS(uint8_t* r) {
    ret_code_t err_code;
    uint8_t reg = APDS_REG_GSTATUS;

    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    return true;
}

bool getGFLVL(uint8_t* r) {
    ret_code_t err_code;
    uint8_t reg = APDS_REG_GFLVL;

    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    return true;
}

bool getENABLE(uint8_t* r) {
    ret_code_t err_code;
    uint8_t reg = APDS_REG_ENABLE;

    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, r, 1);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    return true;
}

bool setENABLE(uint8_t r) {
    ret_code_t err_code;
    uint8_t reg[2] = {APDS_REG_ENABLE, r};

    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, reg, sizeof(reg), false);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    return true;
}

int readGesture() {
    int gesture = _detectedGesture;
    _detectedGesture = GESTURE_NONE;
    return gesture;
} 

int gestureFIFOAvailable() {
    uint8_t r;
    nrf_delay_ms(5);

    if (!getGSTATUS(&r)) return -1;
    nrf_delay_ms(5);

    if ((r & 0x01U) == 0) return -2; // GVALID(Gesture FIFO Data): GSTATUS<0>.
    nrf_delay_ms(5);

    if (!getGFLVL(&r)) return -3;
    nrf_delay_ms(5);

    return r;
}

bool readGFIFO(uint8_t* buf, uint8_t len) {
    ret_code_t err_code;
    uint8_t reg = APDS_REG_GFIFO;

    err_code = nrf_drv_twi_tx(&m_twi, APDS_ADDR, &reg, 1, false);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    err_code = nrf_drv_twi_rx(&m_twi, APDS_ADDR, buf, len);
    if (err_code != 0) return false;
    nrf_delay_ms(10);

    return true;
}

bool enableGesture() {
    uint8_t r;
    nrf_delay_ms(10);

    if (!getENABLE(&r)) return false;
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

int handleGesture() {
  // You may change the threshold for better use of gesture sensing
  const int gestureThreshold = 30;
  nrf_delay_ms(10);

  int available = gestureFIFOAvailable();
  NRF_LOG_INFO("Available: %d", available);
  if (available <= 0) return 0;

  uint8_t fifo_data[32*4]; // 4 bytes * 4 registers (u, d, l, r)
  if (!readGFIFO(fifo_data, available * 4)) return 0;
  nrf_delay_ms(10);

  for (int i = 0; i+3 < available*4; i+=4) {
    uint8_t u,d,l,r;
    u = fifo_data[i];
    d = fifo_data[i+1];
    l = fifo_data[i+2];
    r = fifo_data[i+3];
    // NRF_LOG_INFO("%x,%x,%x,%x",u,d,l,r);

    if ((u<gestureThreshold) && (d<gestureThreshold) && (l<gestureThreshold) && (r<gestureThreshold)) {
	  _gestureIn = true;
	  if (_gestureDirInX != 0 || _gestureDirInY != 0) {
	    int totalX = _gestureDirInX - _gestureDirectionX;
	    int totalY = _gestureDirInY - _gestureDirectionY;
	    // NRF_LOG_INFO("OUT %d, %d",totalX,totalY);

	    if (totalX < -_gestureSensitivity) { _detectedGesture = GESTURE_LEFT; }
	    if (totalX > _gestureSensitivity) { _detectedGesture = GESTURE_RIGHT; }

	    if (totalY < -_gestureSensitivity) { _detectedGesture = GESTURE_DOWN; }
	    if (totalY > _gestureSensitivity) { _detectedGesture = GESTURE_UP; }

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
/******************** Functions for gesture sensing ********************/
/***********************************************************************/


/**
 * UART initialization.
 */
void twi_init (void)
{
    ret_code_t err_code;

    const nrf_drv_twi_config_t twi_apds_config = {
       .scl                = ARDUINO_SCL_PIN,
       .sda                = ARDUINO_SDA_PIN,
       .frequency          = NRF_DRV_TWI_FREQ_100K,
       .interrupt_priority = APP_IRQ_PRIORITY_HIGH,
       .clear_bus_init     = false
    };

    err_code = nrf_drv_twi_init(&m_twi, &twi_apds_config, NULL, NULL);
    APP_ERROR_CHECK(err_code);

    nrf_drv_twi_enable(&m_twi);

    // To secure correct signal levels on the pins used by the TWI master when the system is in OFF mode, and
    // when the TWI master is disabled, SDA and SCL pins must be configured in the GPIO peripheral as follows:
    // SCL as specified in PSEL.SCL: Input H0D1
    // SDA as specified in PSEL.SDA: Input H0D1
    nrf_gpio_cfg(
        ARDUINO_SDA_PIN,
        NRF_GPIO_PIN_DIR_INPUT,
        NRF_GPIO_PIN_INPUT_CONNECT,
        NRF_GPIO_PIN_PULLUP,
        NRF_GPIO_PIN_H0D1,
        NRF_GPIO_PIN_NOSENSE
    );
    nrf_gpio_cfg(
        ARDUINO_SCL_PIN,
        NRF_GPIO_PIN_DIR_INPUT,
        NRF_GPIO_PIN_INPUT_CONNECT,
        NRF_GPIO_PIN_PULLUP,
        NRF_GPIO_PIN_H0D1,
        NRF_GPIO_PIN_NOSENSE
    );
}


/* LAB 2: Show Me the Display */
int main(void)
{
    /**********************************************/
    /* All the initialization should be done here */
    // Please read the lab document carefully!
    pullup_init();

    APP_ERROR_CHECK(NRF_LOG_INIT(NULL));
    NRF_LOG_DEFAULT_BACKENDS_INIT();

    NRF_LOG_INFO("\r\nLab2 started.");
    NRF_LOG_FLUSH();
    twi_init();
    APDS_init();
    OLED_init();
    APP_ERROR_CHECK(OLED_display_init());
    APP_ERROR_CHECK(OLED_clear());
    bsp_board_init(BSP_INIT_LEDS);
    /**********************************************/

    while(true) {
        // Enable the Gesture Sensor
        if (!_gestureEnabled) enableGesture();

        handleGesture();

        /******************************************/
        /* Control the LEDs from detected gesture */
        int gesture = readGesture();

        bsp_board_leds_off();
        
        switch (gesture) {
            case GESTURE_UP:                            // red
                bsp_board_led_on(LED_R_IDX);
                break;
            case GESTURE_DOWN:                          // blue
                bsp_board_led_on(LED_B_IDX);
                break;
            case GESTURE_LEFT:                          // green
                bsp_board_led_on(LED_G_IDX);
                break;
            case GESTURE_RIGHT:                         // white
                bsp_board_leds_on();
                break;
            default:                                    // hold current color
                break;
        }

        if (gesture != GESTURE_NONE) {
            NRF_LOG_INFO("gesture: %d", gesture);
            NRF_LOG_FLUSH();
        }
        /******************************************/
    }
}
