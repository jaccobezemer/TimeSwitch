# TimeSwitch

![Static Badge](https://img.shields.io/badge/DEVICE-LILYGO_T7--S3-8A2BE2) ![Static Badge](https://img.shields.io/badge/MCU-ESP32--S3-8A2BE2)
![Static Badge](https://img.shields.io/badge/OS-FreeRTOS-green) ![Static Badge](https://img.shields.io/badge/SDK-ESP--IDF%20v5.x-blue)

8-kanaals schakelklok gebouwd op een **LILYGO T7-S3**. Stuurt tot 8 relais aan op basis van een instelbaar weekschema per relais. Ondersteunt zowel gewone relais als bistabiele impulsrelais. Volledig bedienbaar via een mobiel-vriendelijke webinterface én via 8 fysieke schakelaars.

## Functies

- Tot 8 relais, elk met een eigen weekschema (Ma t/m Zo, aan- en uitschakeltijd per dag)
- Ondersteuning voor **gewone relais** (GPIO hoog/laag) én **bistabiele impulsrelais** (puls om toestand te wisselen)
- Pulsduur en relaistype per relais instelbaar via de webinterface, opgeslagen in NVS
- Ingebouwde spreiding van pulsen voorkomt PSU-overbelasting bij gelijktijdig schakelen
- **8 fysieke schakelaars** via MCP23017 I2C GPIO-expander, interrupt-driven (geen polling)
- Override per relais: handmatige bediening via schakelaar of web negeert het schema tot de volgende schema-overgang
- Real-time statusupdates via **WebSocket** — pagina blijft synchroon zonder herladen
- **1.77" TFT display** (128×160, landscape) met home screen: datum/tijd, relay-namen en 24-uurs schema-tijdlijn per relais
- **QR-code op display** bij activering AP-modus — scan met telefoon verbindt direct met het configuratienetwerk
- **Backlight PWM** instelbaar via webinterface (0–100%), opgeslagen in NVS
- **Status LED** (WS2812B RGB) met visuele indicatie voor WiFi-status en tijdssynchronisatie
- **DS1307 RTC** als tijdsfallback: houdt de klok bij als er geen WiFi/NTP beschikbaar is
- WiFi-modus instelbaar: standalone (geen WiFi) of automatisch verbinden
- OTA firmware-update via browser met voortgangsbalk en automatische herdetectie
- WiFi configuratie via captive portal (geen hardcoded credentials)
- Automatische tijdsynchronisatie via NTP (CET/CEST tijdzone)
- **AP-modus** via long press op BOOT-knop: start configuratie-netwerk + QR-code, tweede long press deactiveert

## Hardware

| Component         | Details                                          |
| ----------------- | ------------------------------------------------ |
| Board             | LILYGO T7-S3                                     |
| MCU               | ESP32-S3, 240 MHz dual-core                      |
| Flash             | 16 MB                                            |
| PSRAM             | 8 MB (Octal)                                     |
| Display           | 1.77" ST7735 TFT, 128×160 px, SPI               |
| Schakelaars       | 8× constante contacten via MCP23017 (I2C)        |
| LED-indicatoren   | 8× via MCP23017 PORTB (active-low)               |
| Status LED        | WS2812B RGB (GPIO10, RMT)                        |
| RTC               | DS1307 (I2C, gedeelde bus met MCP23017)          |
| Relais            | Tot 8 stuks                                      |

## GPIO-pinout

### Relais

| Relais | GPIO    |
| ------ | ------- |
| 1      | GPIO1   |
| 2      | GPIO3   |
| 3      | GPIO4   |
| 4      | GPIO5   |
| 5      | GPIO6   |
| 6      | GPIO7   |
| 7      | GPIO8   |
| 8      | GPIO9   |

### Display (SPI)

| Signaal | GPIO   |
| ------- | ------ |
| SCLK    | GPIO12 |
| MOSI    | GPIO13 |
| CS      | GPIO14 |
| DC      | GPIO15 |
| RST     | GPIO16 |
| BLK     | GPIO18 (PWM via LEDC) |

### Overig

| Functie           | GPIO   | Opmerking                              |
| ----------------- | ------ | -------------------------------------- |
| Status LED        | GPIO10 | WS2812B, RMT                          |
| MCP23017 INT      | GPIO11 | INTA, active-low, interrupt-driven    |
| I2C SDA           | GPIO21 | MCP23017 + DS1307                     |
| I2C SCL           | GPIO38 | MCP23017 + DS1307                     |
| Action button     | GPIO0  | BOOT-knop, active-low                 |
| Battery detect    | GPIO2  | Ingebouwd op T7-S3, niet gebruiken    |
| UART TX/RX        | GPIO43/44 | Vrijgehouden voor debugging        |

Het aantal actieve relais is instelbaar via `NUM_RELAYS` in `hardware.h`.

## Relay types

**Normaal relais** — GPIO hoog = aan, GPIO laag = uit.

**Bistabiel (impuls) relais** — elke schakelactie stuurt een puls op de GPIO. De pulsduur is standaard `RELAY_PULSE_MS` (250 ms) en per relais aanpasbaar via de webinterface. Bij gelijktijdig schakelen worden pulsen automatisch gespreid over `RELAY_INTER_PULSE_MS` (150 ms) om de voeding niet te overbelasten.

## MCP23017 schakelaar- en LED-module

De MCP23017 is een I2C GPIO-expander met twee 8-bits poorten:

- **PORTA** — 8 schakelaar-ingangen (active-low, interne pull-up). Genereert een hardware-interrupt op elke wijziging; de firmware pollt niet actief.
- **PORTB** — 8 LED-uitgangen (active-low: VCC → weerstand → LED → PORTB-pin).

Adres: `0x20` (A0/A1/A2 naar GND). De module deelt de I2C-bus met de DS1307 RTC.

## Display

Het 1.77" ST7735 TFT-display (128×160 px) wordt in **landscape** (160×128 logisch) weergegeven via een 90° software-rotatie in LVGL.

### Home screen

```
┌──────────────────────────────────────────────────────────────┐
│  di 01 jul                               14:23:45           │  ← statusbalk
├──────────────────────────────────────────────────────────────┤
│  ● Tuinpomp    [░░░░▓▓▓▓▓░░░░░░░░░░░░░|░░░░░░░░░░░░░░░░░░] │
│  ● Verlichting [░░░░░░░░░░░░░▓▓▓▓░░░░|░░░░░░░░░░░░░░░░░░░] │
│  ● Relay 3     [░░░░░░░░░░░░░░░░░░░░░|░░░░░░░░░░░░░░░░░░░] │
│  …                                   ^nu                     │
└──────────────────────────────────────────────────────────────┘
```

- **Statusbalk**: datum (dag dd mmm) links, tijd (HH:MM:SS) rechts; update elke seconde
- **Gekleurde stip**: actuele hardware-staat (groen = aan, rood = uit)
- **Relay naam**: afgekapt op ~7 tekens
- **24-uurs tijdlijn**: groen blok = schema AAN; gele verticale lijn = huidige tijd
- Overnight-schema's (bv. 22:00–06:00) worden weergegeven als twee aaneengesloten blokken

### QR-scherm (AP-modus)

Bij activering van de AP-modus via long press verschijnt automatisch een QR-code die de telefoon verbindt met het netwerk `TimeSwitch-Setup` en de configuratiepagina opent.

### Backlight

Helderheid instelbaar via de webinterface (0–100%), opgeslagen in NVS. Standaard 50%.

## Actionbutton (BOOT-knop, GPIO0)

| Actie        | Gedrag                                                              |
| ------------ | ------------------------------------------------------------------- |
| Short press  | Bladert naar de volgende displaypagina                             |
| Long press   | Activeert AP-modus + QR-code op display; nogmaals: deactiveert AP |

## Status LED (WS2812B)

| Kleur / gedrag   | Betekenis                            |
| ---------------- | ------------------------------------ |
| Groen            | Normaal, WiFi verbonden, tijd gesynchroniseerd |
| Blauw knipperend | Verbinding maken met WiFi            |
| Geel             | Geen WiFi-credentials ingesteld      |
| Rood             | Tijd niet gesynchroniseerd / RTC ongeldig |

## Projectstructuur

```text
main/
├── main.c              Entry point, schema-check loop (elke 5s), override-logica,
│                       MCP23017 schakelaar-task, DS1307 RTC init
├── hardware.h          GPIO-pinnen, relay types, puls-timing, NUM_RELAYS
├── Kconfig.projbuild   WiFi-modus, hostname, NTP-server, tijdzone (menuconfig)
├── relay/              Relay aansturing: normaal + impuls, timer-gebaseerde puls,
│                       automatische spreiding bij gelijktijdige schakelingen
├── settings/           NVS-opslag: weekschema, relaynamen, relay type + pulse_ms,
│                       WiFi-modus, backlight percentage
├── wifi/               WiFi manager, captive portal, DNS-hijack (AP-modus)
├── time/               NTP synchronisatie, tijdzone, RTC-koppeling
├── display/            LVGL home screen (tijdlijn), QR-scherm, backlight PWM
├── status_led/         WS2812B status LED via RMT
└── ota/                HTTP-server: webinterface, REST API, WebSocket, OTA-update
```

## Webinterface

| URL                    | Omschrijving                                       |
| ---------------------- | -------------------------------------------------- |
| `http://<ip>/`         | Relais overzicht, schakelknoppen, real-time status |
| `http://<ip>/schedule` | Weekschema instellen per relais                    |
| `http://<ip>/names`    | Relaynamen, type en pulsduur instellen             |
| `http://<ip>/settings` | WiFi-modus en backlight-helderheid                 |
| `http://<ip>/update`   | OTA firmware-update met voortgangsbalk             |

## Bouwen

Vereist ESP-IDF v5.2 of hoger.

```bash
idf.py build
idf.py -p <poort> flash monitor
```

## Eerste opstart

1. Houd de BOOT-knop 2 seconden ingedrukt → AP-modus start, display toont QR-code
2. Scan de QR-code met de telefoon → verbindt automatisch met `TimeSwitch-Setup`
3. Configureer WiFi-credentials via de webinterface
4. Apparaat herstart en verbindt automatisch met het ingestelde netwerk
5. Tijd wordt gesynchroniseerd via NTP zodra WiFi actief is; DS1307 RTC bewaart de tijd bij stroomuitval

## Override-gedrag

- Handmatig schakelen (via schakelaar of web) terwijl het schema iets anders zegt → **override actief**
- Override eindigt automatisch bij de volgende schema-overgang

## OTA update

Ga naar `http://<ip>/update`, selecteer een `.bin` bestand en klik Upload. Een voortgangsbalk toont de uploadstatus. Na een succesvolle flash herstart het apparaat automatisch en wacht de browser tot het apparaat terug online is.
