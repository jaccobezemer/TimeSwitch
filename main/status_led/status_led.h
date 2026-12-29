// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef STATUS_LED_H
#define STATUS_LED_H

typedef enum {
    STATUS_NORMAL,             // continu groen      — tijd geldig, alles OK
    STATUS_RTC_INVALID,        // knipperend rood    — geen geldige tijd (RTC leeg/onbetrouwbaar, nog niet ingesteld)
    STATUS_NO_WIFI_CREDS,      // knipperend blauw   — geen WiFi-credentials (AP/configuratiemodus)
    STATUS_WIFI_DISCONNECTED,  // ademend blauw      — WiFi niet verbonden
    STATUS_OTA,                // knipperend oranje  — OTA update bezig
} status_led_state_t;

void status_led_init(void);
void status_led_set(status_led_state_t state);

#endif // STATUS_LED_H
