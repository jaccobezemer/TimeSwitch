#ifndef STATUS_LED_H
#define STATUS_LED_H

typedef enum {
    STATUS_NORMAL,             // continu groen  — WiFi + tijd OK
    STATUS_NO_WIFI_CREDS,      // knipperend blauw — geen WiFi-credentials
    STATUS_WIFI_DISCONNECTED,  // ademend blauw  — WiFi niet verbonden
    STATUS_TIME_NOT_SYNCED,    // continu paars  — tijd niet gesynchroniseerd
    STATUS_OTA,                // knipperend oranje — OTA update bezig
} status_led_state_t;

void status_led_init(void);
void status_led_set(status_led_state_t state);

#endif // STATUS_LED_H
