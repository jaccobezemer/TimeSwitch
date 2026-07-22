#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

void display_init(void);
void display_set_backlight(uint8_t pct);  // 0–100
void display_show_home(void);
void display_update_relay_states(void);
void display_show_qr_ap(void);
void display_show_qr_url(const char *url);
void display_hide_qr_ap(void);
void display_next_page(void);

#endif // DISPLAY_H
