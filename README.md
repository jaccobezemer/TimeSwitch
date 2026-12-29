# TimeSwitch

![Static Badge](https://img.shields.io/badge/DEVICE-LILYGO_T7--S3-8A2BE2) ![Static Badge](https://img.shields.io/badge/MCU-ESP32--S3-8A2BE2)
![Static Badge](https://img.shields.io/badge/OS-FreeRTOS-green) ![Static Badge](https://img.shields.io/badge/SDK-ESP--IDF%20v5.x-blue)

8-kanaals schakelklok gebouwd op een **LILYGO T7-S3**, op een zelf ontworpen PCB in een DIN-rail behuizing voor de meterkast. Stuurt tot 8 relais aan op basis van een instelbaar weekschema per relais. Ondersteunt zowel gewone relais als bistabiele impulsrelais. Volledig bedienbaar via een mobiel-vriendelijke webinterface, via 8 fysieke schakelaars/drukknoppen, én via het ingebouwde display.

## Foto's

| Front — hoofdscherm | Front — commissioning (QR) |
| --- | --- |
| ![Hoofdscherm in de DIN-behuizing](images/IMG_9047.JPEG) | ![QR-code om te verbinden met het configuratienetwerk](images/IMG_9048.JPEG) |

| Custom PCB (boven) | Custom PCB (onder) |
| --- | --- |
| ![Bovenzijde van de custom PCB met T7-S3, voeding en RTC-batterij](images/IMG_9006.JPEG) | ![Onderzijde van de custom PCB](images/IMG_9004.JPEG) |

## Functies

- Tot 8 relais, elk met een eigen weekschema (Ma t/m Zo, aan- en uitschakeltijd per dag)
- Ondersteuning voor **gewone relais** (GPIO hoog/laag) én **bistabiele impulsrelais** (puls om toestand te wisselen)
- Naam, relaistype en pulsduur per relais instelbaar via de webinterface, opgeslagen in NVS
- Ingebouwde spreiding van pulsen voorkomt PSU-overbelasting bij gelijktijdig schakelen
- **8 fysieke schakelaar-ingangen** via een MCP23017 I2C GPIO-expander, interrupt-driven (geen polling)
- Per schakelaar-ingang instelbaar of het een **gewone schakelaar** (stand = relaisstatus) of een **drukknop** (elke druk wisselt het relais) is
- **Schema negeren** (override) per relais: handmatig schakelen laat het schema tijdelijk los
  - Standaard blijft dat gelden tot de eerstvolgende schema-overgang
  - Optioneel per relais een **automatische terugvaltijd in seconden** instellen — geldt alleen als je het relais handmatig vroeg AANzet terwijl het schema nog UIT voorschrijft; na de ingestelde tijd valt het relais dan vanzelf terug op het schema
- Real-time statusupdates via **WebSocket** — de webpagina blijft synchroon zonder herladen
- **TFT-display** met startscherm: datum, IP-adres en tijd in de statusbalk, relaisnamen en een 24-uurs schema-tijdlijn per relais
- **QR-code op het display** bij het opzetten van het configuratienetwerk — scan met de telefoon om direct te verbinden
- Eén druk op de knop schakelt (bij een actieve WiFi-verbinding) tussen het startscherm en een QR-code naar de webinterface
- **Schermhelderheid** instelbaar via de webinterface (0–100%); tijdens het configureren van WiFi springt het scherm automatisch naar volle helderheid
- **Statuslampje** (RGB) met een kleur/knipperpatroon per toestand (WiFi, tijdsynchronisatie, configuratiemodus)
- **RTC-back-up**: houdt de klok bij zonder WiFi/stroom; DS3231 (aanbevolen) of DS1307, instelbaar in de firmware
- WiFi-modus instelbaar: standalone (WiFi alleen tijdelijk via de knop) of automatisch verbinden bij opstarten
- Configuratienetwerk sluit zichzelf automatisch af zodra de verbinding niet meer nodig is
- OTA firmware-update via de browser met voortgangsbalk en automatische herdetectie na herstart
- WiFi-instellingen via een captive portal (geen hardcoded inloggegevens in de firmware)
- Automatische tijdsynchronisatie via NTP (CET/CEST tijdzone)
- Apparaat op afstand **herstarten** of naar **fabrieksinstellingen** terugzetten — via de webinterface, of via een lange druk op de knop
- Eén instellingenpagina voor alles: relais, schakelaars, scherm, WiFi, tijd, firmware en systeembeheer

## Hardware

| Component         | Details                                          |
| ------------------ | ------------------------------------------------ |
| Board             | LILYGO T7-S3                                     |
| MCU               | ESP32-S3, 240 MHz dual-core                      |
| Flash             | 16 MB                                            |
| PSRAM             | 8 MB (Octal)                                     |
| Display           | TFT, SPI (ST7789 240×280 of ST7735 128×160, instelbaar) |
| Schakelaars       | 8× via MCP23017 (I2C), per stuk schakelaar of drukknop |
| LED-indicatoren   | 8× via MCP23017 PORTB (active-low)               |
| Status-LED        | WS2812B RGB, standaard op de custom PCB (RMT-aangestuurd) |
| RTC               | DS3231 (aanbevolen) of DS1307, gedeelde I2C-bus met de MCP23017 |
| Relais            | Tot 8 stuks                                      |
| Voeding           | 230V AC → 5V via Hi-Link module op de PCB        |

De custom PCB (foto's hierboven) huisvest de LILYGO T7-S3-module, de MCP23017, de RTC met back-up-batterij, de 230V-naar-5V-voeding en de schroefklemmen voor relais- en schakelaarbedrading.

## GPIO-pinout

### Relais

| Relais | GPIO   |
| ------ | ------ |
| 1      | GPIO3  |
| 2      | GPIO1  |
| 3      | GPIO5  |
| 4      | GPIO4  |
| 5      | GPIO7  |
| 6      | GPIO6  |
| 7      | GPIO9  |
| 8      | GPIO8  |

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

| Functie              | GPIO      | Opmerking                                       |
| -------------------- | --------- | ------------------------------------------------ |
| Status-LED           | GPIO10    | WS2812B op de custom PCB, RMT-aangestuurd        |
| MCP23017 INT         | GPIO11    | INTA, active-low, interrupt-driven               |
| I2C SDA              | GPIO21    | MCP23017 + RTC                                   |
| I2C SCL              | GPIO38    | MCP23017 + RTC                                   |
| Actionbutton         | GPIO0     | BOOT-knop op de T7-S3, active-low                |
| Extern bedieningsknop| GPIO47    | Zelfde functie als de BOOT-knop, uitgevoerd op de behuizing |
| Battery detect       | GPIO2     | Ingebouwd op de T7-S3, niet gebruiken            |
| UART TX/RX           | GPIO43/44 | Vrijgehouden voor debugging                      |

Het aantal actieve relais is instelbaar via `NUM_RELAYS` in `hardware.h`.

## Relay types

**Normaal relais** — GPIO hoog = aan, GPIO laag = uit.

**Bistabiel (impuls) relais** — elke schakelactie stuurt een korte puls op de GPIO. De pulsduur is standaard 250 ms en per relais aanpasbaar via de webinterface. Bij gelijktijdig schakelen worden pulsen automatisch gespreid om de voeding niet te overbelasten.

## Schakelaars

Elk van de 8 schakelaar-ingangen (op de MCP23017) kan onafhankelijk ingesteld worden als:

- **Schakelaar** — de stand van de schakelaar bepaalt direct de status van het relais (aan = aan, uit = uit).
- **Drukknop** — een momentschakelaar (drukknop, veert terug): elke druk wisselt het relais van aan naar uit of andersom. Loslaten doet niets.

Deze keuze staat op de instellingenpagina onder **Schakelaars instellingen**.

## Display

Het display toont een startscherm met per relais een naam, een statusindicator en een 24-uurs tijdlijn die laat zien wanneer het relais volgens schema aan staat, met een verticale lijn op de huidige tijd. De statusbalk bovenin toont datum, IP-adres (zodra verbonden) en tijd.

Zodra het configuratienetwerk actief is (zie hieronder), toont het display in plaats daarvan een QR-code — scannen met de telefoon verbindt direct en opent de webinterface.

## Bediening via de knop

Er zijn twee identieke knoppen: de BOOT-knop op de T7-S3-module en een extra externe knop op de behuizing.

| Actie                | Gedrag                                                                 |
| --------------------- | ----------------------------------------------------------------------- |
| Korte druk           | Bladert naar de volgende displaypagina, of (bij actieve WiFi-verbinding) schakelt tussen het startscherm en een QR-code naar de webinterface |
| Lange druk (2 s)     | Zet het configuratienetwerk aan of uit, met QR-code op het display     |
| Lange druk (5 s)     | Herstart het apparaat                                                  |
| Lange druk (10 s)    | Zet alle instellingen terug naar fabrieksinstellingen en herstart      |

Bij 5 en 10 seconden verschijnt eerst een waarschuwing op het display; loslaten voert de actie uit.

## Status-LED

| Kleur / gedrag   | Betekenis                                       |
| ---------------- | ------------------------------------------------ |
| Groen            | Normaal, WiFi verbonden, tijd gesynchroniseerd  |
| Ademend blauw    | WiFi niet verbonden                              |
| Knipperend blauw | Configuratienetwerk actief (geen WiFi-gegevens) |
| Knipperend rood  | Tijd niet gesynchroniseerd / RTC ongeldig       |
| Knipperend oranje| Firmware-update bezig                            |

## Instellingenpagina

Alle configuratie is gebundeld op één pagina (`/settings`), opgebouwd uit uitklapbare panelen:

- **Relais instellingen** — naam, type (normaal/bistabiel) en pulsduur per relais
- **Schakelaars instellingen** — schakelaar of drukknop per ingang, plus optioneel een terugvaltijd in seconden voor "schema negeren"
- **Schermhelderheid**
- **WiFi-modus** — standalone of automatisch verbinden
- **Tijd instellen** — handmatig, als fallback zonder NTP
- **Firmware update** — uploaden van een nieuwe `.bin`, met voortgangsbalk
- **Systeem** — herstarten of terugzetten naar fabrieksinstellingen

## Webinterface

| URL                    | Omschrijving                                        |
| ----------------------- | ---------------------------------------------------- |
| `http://<ip>/`         | Relais-overzicht met schakelknoppen, real-time status |
| `http://<ip>/schedule` | Weekschema per relais bekijken en bewerken           |
| `http://<ip>/settings` | Alle instellingen (zie hierboven)                    |

## Bouwen

Vereist ESP-IDF v5.2 of hoger.

```bash
idf.py build
idf.py -p <poort> flash monitor
```

## Eerste opstart

1. Houd een van de knoppen 2 seconden ingedrukt → het configuratienetwerk start, het display toont een QR-code
2. Scan de QR-code met de telefoon → verbindt automatisch met `TimeSwitch-Setup`
3. Configureer de WiFi-gegevens via de webinterface
4. Het apparaat herstart en verbindt automatisch met het ingestelde netwerk
5. De tijd wordt gesynchroniseerd via NTP zodra WiFi actief is; de RTC bewaart de tijd bij stroomuitval

## Schema negeren (override)

- Handmatig schakelen (via schakelaar, drukknop of webinterface) terwijl het schema iets anders voorschrijft → het relais "negeert" tijdelijk het schema.
- Standaard blijft dat zo tot de eerstvolgende schema-overgang.
- Per relais kan een terugvaltijd (in seconden) ingesteld worden: dan valt een handmatig vroeg ingeschakeld relais na die tijd vanzelf terug naar de "uit"-stand van het schema. Dit geldt alleen voor het vroegtijdig aanzetten van een relais dat volgens schema uit hoort te staan — niet voor het uitzetten van een relais dat volgens schema aan hoort te staan.
- Is er voor de betreffende dag geen schema actief, dan is er ook niets om te negeren: het relais blijft gewoon staan zoals handmatig ingesteld.

## OTA update

Ga naar **Instellingen → Firmware update**, selecteer een `.bin`-bestand en klik op Upload. Een voortgangsbalk toont de uploadstatus. Na een succesvolle flash herstart het apparaat automatisch en wacht de browser tot het apparaat weer online is.

## Documentatie van de onderdelen

- LILYGO T7-S3 (schema en pinmap): [Xinyuan-LilyGO/T7-S3](https://github.com/Xinyuan-LilyGO/T7-S3)
- MCP23017 (datasheet): [Microchip](https://www.microchip.com/en-us/product/mcp23017)

## Licentie

Copyright 2026 Jacco Bezemer. Uitgebracht onder de [Mozilla Public License 2.0](LICENSE).

Dit project begon met het voorbeeld [esp32-2432S028R](https://github.com/limpens/esp32-2432S028R) van limpens
(MIT, Copyright (c) 2024 limpens).

Gebruik op eigen risico: er is geen garantie, zie de licentietekst.
