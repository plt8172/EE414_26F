#include "app_util_platform.h"

void ssd1306_init(void);

ret_code_t OLED_show_logo(void);
ret_code_t OLED_show_clock(char *time);
ret_code_t OLED_set_inverted(bool inverted);