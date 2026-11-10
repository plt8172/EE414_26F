#include "app_util_platform.h"

enum {
  GESTURE_NONE = -1,
  GESTURE_UP = 0,
  GESTURE_DOWN = 1,
  GESTURE_LEFT = 2,
  GESTURE_RIGHT = 3
};

void prox_int_clr(void);

void apds9960_init(void);

bool enableGesture(void);
int readGesture(void);
int handleGesture(void);
bool apds_switch_to_gesture(void);
bool apds_switch_to_prox(void);