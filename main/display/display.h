// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>
#include <stdbool.h>

void display_init(void);
void display_set_backlight(uint8_t pct);  // 0–100
void display_set_ip(const char *ip);      // NULL to restore date
bool display_qr_is_showing(void);
void display_show_restart_warning(bool factory_mode);
void display_hide_restart_warning(void);
void display_show_home(void);
void display_update_relay_states(void);
void display_show_qr_ap(void);
void display_show_qr_url(const char *url);
void display_hide_qr_ap(void);
void display_next_page(void);

#endif // DISPLAY_H
