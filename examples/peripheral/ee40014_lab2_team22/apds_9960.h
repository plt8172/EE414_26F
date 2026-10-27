#include "app_util_platform.h"

enum {
  GESTURE_NONE = -1,
  GESTURE_UP = 0,
  GESTURE_DOWN = 1,
  GESTURE_LEFT = 2,
  GESTURE_RIGHT = 3
};

void apds9960_init(void);

int readGesture();
bool enableGesture();
int handleGesture();
