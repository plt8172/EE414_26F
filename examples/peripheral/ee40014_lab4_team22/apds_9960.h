#include "app_util_platform.h"

enum {
  GESTURE_NONE = -1,
  GESTURE_UP = 0,
  GESTURE_DOWN = 1,
  GESTURE_LEFT = 2,
  GESTURE_RIGHT = 3
};

void apds_prox_int_clear(void);

void apds_init(void);

int apds_read_gesture(void);
void apds_handle_gesture(void);
bool apds_switch_to_gesture(void);
bool apds_switch_to_prox(void);