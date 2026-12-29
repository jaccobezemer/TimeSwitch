// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef HARDWARE_H
#define HARDWARE_H

// GPIO pins for 8 relays on LILYGO T7-S3
// GPIO2 = battery detection, GPIO17 = LED, GPIO43/44 = UART — niet gebruiken
#define RELAY_1_GPIO GPIO_NUM_3
#define RELAY_2_GPIO GPIO_NUM_1
#define RELAY_3_GPIO GPIO_NUM_5
#define RELAY_4_GPIO GPIO_NUM_4
#define RELAY_5_GPIO GPIO_NUM_7
#define RELAY_6_GPIO GPIO_NUM_6
#define RELAY_7_GPIO GPIO_NUM_9
#define RELAY_8_GPIO GPIO_NUM_8

// Status LED (WS2812B RGB, aangestuurd via RMT)
#define STATUS_LED_GPIO       GPIO_NUM_10   // losse WS2812B op de custom PCB

// ── Display selectie ─────────────────────────────────────────────────────────
// Uncomment het gewenste display. Slechts één tegelijk actief.
// #define DISPLAY_USE_ST7735   // 1.77" ST7735 128×160 (huidig)
#define DISPLAY_USE_ST7789   // 1.3"  ST7789 240×240 (eerste display, geen CS-pin)

#if defined(DISPLAY_USE_ST7735)
#define DISPLAY_SCLK_GPIO     GPIO_NUM_12
#define DISPLAY_MOSI_GPIO     GPIO_NUM_13
#define DISPLAY_CS_GPIO       GPIO_NUM_14
#define DISPLAY_DC_GPIO       GPIO_NUM_15
#define DISPLAY_RST_GPIO      GPIO_NUM_16
#define DISPLAY_BLK_GPIO      GPIO_NUM_18
#define DISPLAY_H_RES         128
#define DISPLAY_V_RES         160
#define DISPLAY_INVERT_COLOR  false
#define DISPLAY_MIRROR_X      true
#define DISPLAY_MIRROR_Y      true
#define DISPLAY_SWAP_XY       false
#define DISPLAY_LV_ROTATION   LV_DISPLAY_ROTATION_90
#define DISPLAY_BUFFER_SIZE   (DISPLAY_H_RES * DISPLAY_V_RES)
#define DISPLAY_BUFF_SPIRAM   true
#define DISPLAY_DOUBLE_BUFFER true
#define DISPLAY_LG_W          DISPLAY_V_RES   // logische breedte na 90° rotatie
#define DISPLAY_LG_H          DISPLAY_H_RES   // logische hoogte  na 90° rotatie
#define DISPLAY_LVGL_HRES     DISPLAY_H_RES   // fysiek: LVGL doet software-rotatie
#define DISPLAY_LVGL_VRES     DISPLAY_V_RES
#define DISPLAY_X_GAP         0
#define DISPLAY_Y_GAP         0
#define DISPLAY_CORNER_R      0
#define DISPLAY_QR_SIZE       80
#define DISPLAY_SPI_QUEUE     10
#define DISPLAY_FONT          lv_font_montserrat_10
#define DISPLAY_FONT_H        10

#elif defined(DISPLAY_USE_ST7789)
#define DISPLAY_SCLK_GPIO     GPIO_NUM_12
#define DISPLAY_MOSI_GPIO     GPIO_NUM_13
#define DISPLAY_CS_GPIO       GPIO_NUM_14
#define DISPLAY_DC_GPIO       GPIO_NUM_15
#define DISPLAY_RST_GPIO      GPIO_NUM_16
#define DISPLAY_BLK_GPIO      GPIO_NUM_18
#define DISPLAY_H_RES         240
#define DISPLAY_V_RES         280            // 1.3" ST7789 240×280
#define DISPLAY_INVERT_COLOR  true           // ST7789 vereist kleurinversie
#define DISPLAY_MIRROR_X      true           // 90° CW landscape via hardware MADCTL
#define DISPLAY_MIRROR_Y      false
#define DISPLAY_SWAP_XY       true           // hardware swap → 280×240 logisch
#define DISPLAY_LV_ROTATION   LV_DISPLAY_ROTATION_0  // geen software rotatie
#define DISPLAY_BUFFER_SIZE   (DISPLAY_H_RES * 20)   // partieel: 4800px < 32KB SPI-chunk
#define DISPLAY_BUFF_SPIRAM   false              // intern SRAM: direct DMA, geen temp-kopie
#define DISPLAY_DOUBLE_BUFFER true
#define DISPLAY_LG_W          DISPLAY_V_RES   // logische breedte na hardware swap = 280
#define DISPLAY_LG_H          DISPLAY_H_RES   // logische hoogte  na hardware swap = 240
#define DISPLAY_LVGL_HRES     DISPLAY_LG_W    // logisch: hardware doet de swap
#define DISPLAY_LVGL_VRES     DISPLAY_LG_H
#define DISPLAY_X_GAP         20              // ST7789 intern 320 rijen, display 280 → offset 20
#define DISPLAY_Y_GAP         0
#define DISPLAY_CORNER_R      18
#define DISPLAY_QR_SIZE       120
#define DISPLAY_SPI_QUEUE     16
#define DISPLAY_FONT          lv_font_montserrat_14
#define DISPLAY_FONT_H        14

#else
#error "Geen display gedefinieerd — kies DISPLAY_USE_ST7735 of DISPLAY_USE_ST7789 in hardware.h"
#endif

// Primary action button: reuses the T7-S3 BOOT button (GPIO0).
// Single press = next display page, long press (2 s) = commissioning mode.
// Active-low — GPIO0 already has an external pull-up for boot strapping.
#define ACTION_BUTTON_GPIO    GPIO_NUM_0

// External commissioning button on DIN enclosure (active-low, internal pull-up).
// Wired to GND when pressed. Same behaviour as ACTION_BUTTON_GPIO.
// Change to any free GPIO if the PCB uses a different pin.
#define EXT_BUTTON_GPIO       GPIO_NUM_47

// I2C bus voor MCP23017: schakelaars en LEDs
#define I2C_SDA_GPIO          GPIO_NUM_21
#define I2C_SCL_GPIO          GPIO_NUM_38

// MCP23017 I2C adres (A0/A1/A2 via jumperweerstand naar GND)
// PORTA = schakelaars (input, interne pull-up), PORTB = LED's (output)
#define MCP23017_ADDR    0x20
#define MCP23017_INT_GPIO GPIO_NUM_11   // INTA, active low, push-pull

#define NUM_RELAYS 8

// Relay types
#define RELAY_TYPE_NORMAL   0   // Standard: GPIO HIGH = ON, GPIO LOW = OFF
#define RELAY_TYPE_IMPULSE  1   // Bistabel: puls op GPIO om toestand te wisselen

// Pulse duration for impulse relays (milliseconds)
#define RELAY_PULSE_MS  250

// Minimum gap between successive impulse relay pulses (milliseconds)
// Prevents overloading the PSU when multiple relays switch at the same time
#define RELAY_INTER_PULSE_MS  150

// Per-relay type — stel in op RELAY_TYPE_NORMAL of RELAY_TYPE_IMPULSE
#define RELAY_1_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_2_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_3_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_4_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_5_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_6_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_7_TYPE  RELAY_TYPE_IMPULSE
#define RELAY_8_TYPE  RELAY_TYPE_IMPULSE

// Schakelaar-input types
#define SWITCH_TYPE_MAINTAINED 0  // schakelaar: positie = relaisstatus
#define SWITCH_TYPE_PULSE      1  // drukknop: elke druk wisselt relaisstatus

// Per-relais schakelaartype — stel in op SWITCH_TYPE_MAINTAINED of SWITCH_TYPE_PULSE
#define RELAY_1_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_2_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_3_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_4_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_5_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_6_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_7_SWITCH_TYPE  SWITCH_TYPE_PULSE
#define RELAY_8_SWITCH_TYPE  SWITCH_TYPE_PULSE

// Per-relais override-timeout in seconden.
// 0 = huidige gedrag: override geldt tot het volgende schema-event.
// >0 = override wordt na dit aantal seconden automatisch opgeheven en het relais
//      valt terug op het schema, ongeacht of er al een schema-overgang was.
#define RELAY_1_OVERRIDE_TIMEOUT_S  0
#define RELAY_2_OVERRIDE_TIMEOUT_S  0
#define RELAY_3_OVERRIDE_TIMEOUT_S  0
#define RELAY_4_OVERRIDE_TIMEOUT_S  0
#define RELAY_5_OVERRIDE_TIMEOUT_S  0
#define RELAY_6_OVERRIDE_TIMEOUT_S  0
#define RELAY_7_OVERRIDE_TIMEOUT_S  0
#define RELAY_8_OVERRIDE_TIMEOUT_S  0

#endif // HARDWARE_H
