#include "app_util_platform.h"

void ssd1306_init(void);
void ssd1306_display_on(void);
void ssd1306_display_off(void);

ret_code_t OLED_show_logo(void);
ret_code_t OLED_show_clock(char *time);
ret_code_t OLED_set_inverted(bool inverted);
