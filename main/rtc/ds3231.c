// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ds3231.h"
#include "esp_log.h"

static const char *TAG = "ds3231";

#define DS3231_ADDR                 0x68
#define DS3231_REG_SECONDS          0x00
#define DS3231_REG_CONTROL          0x0E
#define DS3231_REG_STATUS           0x0F
#define DS3231_CTRL_EOSC            0x80  // bit 7: Enable Oscillator (active-low)
#define DS3231_STATUS_OSF           0x80  // bit 7: Oscillator Stop Flag
#define DS3231_MIN_PLAUSIBLE_YEAR   2024

static i2c_master_dev_handle_t s_dev;
static bool s_present    = false;
static bool s_was_halted = false;

static inline uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v & 0x0F) + ((v >> 4) * 10)); }
static inline uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

bool ds3231_init(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = DS3231_ADDR,
        .scl_speed_hz    = 100000,
    };
    if (i2c_master_bus_add_device(bus, &dev_cfg, &s_dev) != ESP_OK) {
        ESP_LOGW(TAG, "Failed to add DS3231 to I2C bus");
        return false;
    }

    // Probe: read seconds register
    uint8_t reg = DS3231_REG_SECONDS;
    uint8_t sec;
    if (i2c_master_transmit_receive(s_dev, &reg, 1, &sec, 1, 50) != ESP_OK) {
        ESP_LOGW(TAG, "DS3231 not responding (module connected?) — RTC fallback skipped");
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
        return false;
    }

    // Ensure oscillator is enabled: clear EOSC bit (active-low) in Control register.
    reg = DS3231_REG_CONTROL;
    uint8_t ctrl;
    if (i2c_master_transmit_receive(s_dev, &reg, 1, &ctrl, 1, 50) == ESP_OK) {
        if (ctrl & DS3231_CTRL_EOSC) {
            uint8_t buf[2] = { DS3231_REG_CONTROL, (uint8_t)(ctrl & ~DS3231_CTRL_EOSC) };
            i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
        }
    }

    // Check OSF (Oscillator Stop Flag) in Status register.
    // Set means the oscillator stopped at some point — stored time is untrustworthy.
    reg = DS3231_REG_STATUS;
    uint8_t status;
    if (i2c_master_transmit_receive(s_dev, &reg, 1, &status, 1, 50) == ESP_OK) {
        s_was_halted = (status & DS3231_STATUS_OSF) != 0;
        if (s_was_halted) {
            uint8_t buf[2] = { DS3231_REG_STATUS, (uint8_t)(status & ~DS3231_STATUS_OSF) };
            i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
            ESP_LOGW(TAG, "DS3231 OSF flag was set (power lost?) — oscillator restarted, time unreliable");
        }
    }

    s_present = true;
    ESP_LOGI(TAG, "DS3231 found at I2C address 0x%02X", DS3231_ADDR);
    return true;
}

bool ds3231_is_present(void)
{
    return s_present;
}

bool ds3231_was_halted(void)
{
    return s_was_halted;
}

bool ds3231_time_is_plausible(const struct tm *t)
{
    if (!t) return false;
    int year = t->tm_year + 1900;
    if (year < DS3231_MIN_PLAUSIBLE_YEAR || year > 2099) return false;
    if (t->tm_mon  < 0 || t->tm_mon  > 11) return false;
    if (t->tm_mday < 1 || t->tm_mday > 31) return false;
    if (t->tm_hour < 0 || t->tm_hour > 23) return false;
    if (t->tm_min  < 0 || t->tm_min  > 59) return false;
    if (t->tm_sec  < 0 || t->tm_sec  > 59) return false;
    return true;
}

bool ds3231_get_time(struct tm *out_tm)
{
    if (!s_present || !out_tm) return false;

    uint8_t reg = DS3231_REG_SECONDS;
    uint8_t buf[7];
    if (i2c_master_transmit_receive(s_dev, &reg, 1, buf, sizeof(buf), 50) != ESP_OK)
        return false;

    out_tm->tm_sec   = bcd2bin(buf[0] & 0x7F);
    out_tm->tm_min   = bcd2bin(buf[1]);
    out_tm->tm_hour  = bcd2bin(buf[2] & 0x3F); // always 24 h mode (bit 6 = 0)
    out_tm->tm_wday  = bcd2bin(buf[3]) - 1;    // DS3231: 1-7 -> tm_wday: 0-6
    out_tm->tm_mday  = bcd2bin(buf[4]);
    out_tm->tm_mon   = bcd2bin(buf[5] & 0x1F) - 1; // mask century bit; 1-12 -> 0-11
    out_tm->tm_year  = bcd2bin(buf[6]) + 100;  // 00-99 (2000-2099) -> years since 1900
    out_tm->tm_isdst = -1;
    return true;
}

bool ds3231_set_time(const struct tm *t)
{
    if (!s_present || !t) return false;

    uint8_t buf[8] = {
        DS3231_REG_SECONDS,
        bin2bcd((uint8_t)t->tm_sec),
        bin2bcd((uint8_t)t->tm_min),
        bin2bcd((uint8_t)t->tm_hour),          // 24 h mode
        bin2bcd((uint8_t)(t->tm_wday + 1)),
        bin2bcd((uint8_t)t->tm_mday),
        bin2bcd((uint8_t)(t->tm_mon + 1)),
        bin2bcd((uint8_t)(t->tm_year - 100)),
    };
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 50) == ESP_OK;
}
