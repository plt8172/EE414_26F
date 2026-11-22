#include "app_util_platform.h"

void oled_init(void);
void oled_display_on(void);
void oled_display_off(void);
bool oled_is_display_on(void);

#define OLED_CAT_COUNT 4 // Number of images in the cat gallery

ret_code_t oled_show_logo(void);
ret_code_t oled_show_cat(int i);
ret_code_t oled_show_clock(int sec);
ret_code_t oled_set_inverted(bool inverted);
