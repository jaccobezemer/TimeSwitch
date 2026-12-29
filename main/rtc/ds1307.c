// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ds1307.h"
#include "esp_log.h"

static const char *TAG = "ds1307";

#define DS1307_ADDR             0x68
#define DS1307_REG_SECONDS      0x00
#define DS1307_MIN_PLAUSIBLE_YEAR 2024

static i2c_master_dev_handle_t s_dev;
static bool s_present = false;
static bool s_was_halted = false;

static inline uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v & 0x0F) + ((v >> 4) * 10)); }
static inline uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

bool ds1307_init(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = DS1307_ADDR,
        .scl_speed_hz    = 100000,
    };
    if (i2c_master_bus_add_device(bus, &dev_cfg, &s_dev) != ESP_OK) {
        ESP_LOGW(TAG, "DS1307 toevoegen aan I2C-bus mislukt");
        return false;
    }

    uint8_t reg = DS1307_REG_SECONDS;
    uint8_t sec;
    if (i2c_master_transmit_receive(s_dev, &reg, 1, &sec, 1, 50) != ESP_OK) {
        ESP_LOGW(TAG, "DS1307 reageert niet (RTC-module aangesloten?) — tijd-fallback overgeslagen");
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
        return false;
    }

    // CH-bit (bit7 van secondenregister) stopt de klok; gezet betekent dat VCC én
    // backup-batterij allebei zijn weggevallen — de tijd erna is onbetrouwbaar.
    s_was_halted = (sec & 0x80) != 0;
    if (s_was_halted) {
        uint8_t buf[2] = { DS1307_REG_SECONDS, (uint8_t)(sec & 0x7F) };
        i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
        ESP_LOGW(TAG, "DS1307 CH-bit was gezet (batterij leeg geweest?) — klok herstart, tijd onbetrouwbaar");
    }

    s_present = true;
    ESP_LOGI(TAG, "DS1307 gevonden op I2C-adres 0x%02X", DS1307_ADDR);
    return true;
}

bool ds1307_is_present(void)
{
    return s_present;
}

bool ds1307_was_halted(void)
{
    return s_was_halted;
}

bool ds1307_time_is_plausible(const struct tm *t)
{
    if (!t) return false;
    int year = t->tm_year + 1900;
    if (year < DS1307_MIN_PLAUSIBLE_YEAR || year > 2099) return false;
    if (t->tm_mon  < 0 || t->tm_mon  > 11) return false;
    if (t->tm_mday < 1 || t->tm_mday > 31) return false;
    if (t->tm_hour < 0 || t->tm_hour > 23) return false;
    if (t->tm_min  < 0 || t->tm_min  > 59) return false;
    if (t->tm_sec  < 0 || t->tm_sec  > 59) return false;
    return true;
}

bool ds1307_get_time(struct tm *out_tm)
{
    if (!s_present || !out_tm) return false;

    uint8_t reg = DS1307_REG_SECONDS;
    uint8_t buf[7];
    if (i2c_master_transmit_receive(s_dev, &reg, 1, buf, sizeof(buf), 50) != ESP_OK)
        return false;

    out_tm->tm_sec   = bcd2bin(buf[0] & 0x7F);
    out_tm->tm_min   = bcd2bin(buf[1]);
    out_tm->tm_hour  = bcd2bin(buf[2] & 0x3F); // altijd 24h-modus (bit6=0), zo geschreven door ds1307_set_time
    out_tm->tm_wday  = bcd2bin(buf[3]) - 1;    // DS1307: 1-7 -> tm_wday: 0-6
    out_tm->tm_mday  = bcd2bin(buf[4]);
    out_tm->tm_mon   = bcd2bin(buf[5]) - 1;    // DS1307: 1-12 -> tm_mon: 0-11
    out_tm->tm_year  = bcd2bin(buf[6]) + 100;  // DS1307: 00-99 (2000-2099) -> jaren sinds 1900
    out_tm->tm_isdst = -1;
    return true;
}

bool ds1307_set_time(const struct tm *t)
{
    if (!s_present || !t) return false;

    uint8_t buf[8] = {
        DS1307_REG_SECONDS,
        bin2bcd((uint8_t)t->tm_sec),
        bin2bcd((uint8_t)t->tm_min),
        bin2bcd((uint8_t)t->tm_hour),        // 24h-modus
        bin2bcd((uint8_t)(t->tm_wday + 1)),
        bin2bcd((uint8_t)t->tm_mday),
        bin2bcd((uint8_t)(t->tm_mon + 1)),
        bin2bcd((uint8_t)(t->tm_year - 100)),
    };
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 50) == ESP_OK;
}
