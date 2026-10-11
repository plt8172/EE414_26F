/** 
 *	S25 EE414 Supplementary Code for LAB 1
 *
 *	Students may use the below code blocks freely as they want.
 *	This is NOT a mandatory code that you need to put in your final project.
 *	
 */
 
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


/* Functions for Gesture sensing
 * 
 * You are required to fill in the appropriate register to use the below functions.
 * We denoted the blank as "__" where you have to fill in.
 */

bool getGSTATUS(uint8_t* r) {
  // fill your code
}

bool getGFLVL(uint8_t* r) {
  // fill your code
}

bool getENABLE(uint8_t* r) {
  // fill your code
}

bool setENABLE(uint8_t r) {
  // fill your code
}

int readGesture() {
  int gesture = _detectedGesture;
  _detectedGesture = GESTURE_NONE;
  return gesture;
} 

int gestureFIFOAvailable() {
  uint8_t r;nrf_delay_ms(10);
  if (!getGSTATUS(&r)) return -1;nrf_delay_ms(10);
  // Fill in the appropriate register
  if ((r & __) == __) return -2;nrf_delay_ms(10);
  if (!getGFLVL(&r)) return -3;nrf_delay_ms(10);
  return r;
}

bool enableGesture() {
  uint8_t r;
  nrf_delay_ms(10);
  if (!getENABLE(&r)) return false;
  nrf_delay_ms(10);
  // Fill in the appropriate register
  if ((r & __) != 0) {
    _gestureEnabled = true;
    return true;
  }
  nrf_delay_ms(10);
  // Fill in the appropriate register
  r |= __;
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
  if (available <= 0) return 0;

  uint8_t fifo_data[128];
  uint8_t bytes_read = 
  (fifo_data, available * 4);
  nrf_delay_ms(10);

  for (int i = 0; i+3 < available*4; i+=4) {
    uint8_t u,d,l,r;
    u = fifo_data[i];
    d = fifo_data[i+1];
    l = fifo_data[i+2];
    r = fifo_data[i+3];
    NRF_LOG_INFO("%x,%x,%x,%x",u,d,l,r);

    if ((u<gestureThreshold) && (d<gestureThreshold) && (l<gestureThreshold) && (r<gestureThreshold)) {
	  _gestureIn = true;
	  if (_gestureDirInX != 0 || _gestureDirInY != 0) {
	    int totalX = _gestureDirInX - _gestureDirectionX;
	    int totalY = _gestureDirInY - _gestureDirectionY;
	    NRF_LOG_INFO("OUT %d, %d",totalX,totalY);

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
}


/* LAB 1: Interacting with the World */
int main(void)
{
  /**********************************************/
  /* All the initialization should be done here */
  // Please read the lab document carefully!





  /**********************************************/
	
  while(true){
	// Enable the Gesture Sensor
	if (!_gestureEnabled) enableGesture();

	// Set the Gesture sensing as FIFO
    if (gestureFIFOAvailable() > 0) {
      handleGesture();

	/******************************************/
	/* Control the LEDs from detected gesture */




	/******************************************/
    }
  }
}