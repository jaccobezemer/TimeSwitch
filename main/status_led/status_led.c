// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "status_led.h"
#include "hardware.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <led_strip.h>

static led_strip_handle_t        s_strip;
static volatile status_led_state_t s_state = STATUS_RTC_INVALID;

static void status_led_task(void *arg)
{
    uint32_t tick = 0;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(20));
        tick++;

        uint8_t r = 0, g = 0, b = 0;

        switch (s_state) {
        case STATUS_NORMAL:
            g = 20;
            break;

        case STATUS_RTC_INVALID:
            // Knipperend rood: 500ms aan / 500ms uit
            if ((tick % 50) < 25) r = 20;
            break;

        case STATUS_NO_WIFI_CREDS:
            // Knipperend blauw: 500ms aan / 500ms uit
            if ((tick % 50) < 25) b = 20;
            break;

        case STATUS_WIFI_DISCONNECTED: {
            // Ademend blauw: driehoeksgolf over 2 seconden
            uint32_t phase = tick % 100;
            uint8_t bright = (uint8_t)((phase < 50) ? phase * 20 / 50
                                                     : (100 - phase) * 20 / 50);
            b = bright;
            break;
        }

        case STATUS_OTA:
            // Knipperend oranje: 250ms aan / 250ms uit
            if ((tick % 25) < 13) { r = 20; g = 8; }
            break;
        }

        led_strip_set_pixel(s_strip, 0, r, g, b);
        led_strip_refresh(s_strip);
    }
}

void status_led_init(void)
{
    led_strip_config_t strip_cfg = {
        .strip_gpio_num        = STATUS_LED_GPIO,
        .max_leds              = 1,
        .led_model             = LED_MODEL_WS2812,
#if defined(STATUS_LED_USE_BUILTIN)
        // De ingebouwde LED van de T7-S3 lijkt een ander kleurformaat te gebruiken
        // dan de losse WS2812B op de custom PCB (die is bevestigd RGB). GRB is de
        // gangbare volgorde bij de meeste WS2812-klonen — probeer dit eerst.
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
#else
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_RGB,
#endif
    };
    led_strip_rmt_config_t rmt_cfg = {
        .clk_src       = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip));
    led_strip_clear(s_strip);

    xTaskCreate(status_led_task, "status_led", 2048, NULL, 3, NULL);
}

void status_led_set(status_led_state_t state)
{
    s_state = state;
}
