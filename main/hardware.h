#ifndef HARDWARE_H
#define HARDWARE_H

// GPIO pins for 8 relays on LILYGO T7-S3
// GPIO2 = battery detection, GPIO17 = LED, GPIO43/44 = UART — niet gebruiken
#define RELAY_1_GPIO GPIO_NUM_1
#define RELAY_2_GPIO GPIO_NUM_3
#define RELAY_3_GPIO GPIO_NUM_4
#define RELAY_4_GPIO GPIO_NUM_5
#define RELAY_5_GPIO GPIO_NUM_6
#define RELAY_6_GPIO GPIO_NUM_7
#define RELAY_7_GPIO GPIO_NUM_8
#define RELAY_8_GPIO GPIO_NUM_9

// Status LED (WS2812B RGB, aangestuurd via RMT)
#define STATUS_LED_GPIO       GPIO_NUM_10

// 1.77" TFT display (ST7735, 128x160, SPI: GND/VCC/SCK/SDA/RES/RS(DC)/CS/BLK)
// BLK via GPIO18 met LEDC PWM voor helderheidsregeling
#define DISPLAY_SCLK_GPIO     GPIO_NUM_12
#define DISPLAY_MOSI_GPIO     GPIO_NUM_13
#define DISPLAY_DC_GPIO       GPIO_NUM_15
#define DISPLAY_RST_GPIO      GPIO_NUM_16
#define DISPLAY_CS_GPIO       GPIO_NUM_14
#define DISPLAY_BLK_GPIO      GPIO_NUM_18
#define DISPLAY_H_RES         128
#define DISPLAY_V_RES         160

// Actionbutton: hergebruikt de BOOT-knop van de T7-S3 (GPIO0). Bladeren door
// display-pagina's (short press), AP+webserver activeren (long press).
// Actief laag — GPIO0 heeft al een externe pull-up t.b.v. de boot-strapping.
#define ACTION_BUTTON_GPIO    GPIO_NUM_0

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

#endif // HARDWARE_H
