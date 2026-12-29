// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "time_sync.h"
#include "esp_sntp.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include <string.h>

static const char *TAG = "time_sync";
static bool s_synced = false;
static time_sync_synced_cb_t s_synced_cb = NULL;

static void apply_timezone(void)
{
    setenv("TZ", CONFIG_TIMESWITCH_TIMEZONE, 1);
    tzset();
}

static void sntp_sync_cb(struct timeval *tv)
{
    s_synced = true;
    struct tm t;
    localtime_r(&tv->tv_sec, &t);
    ESP_LOGI(TAG, "Tijd gesynchroniseerd: %04d-%02d-%02d %02d:%02d:%02d",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, t.tm_sec);
    if (s_synced_cb) s_synced_cb(&t);
}

esp_err_t time_sync_init(void)
{
    apply_timezone();

    if (esp_sntp_enabled()) {
        ESP_LOGI(TAG, "SNTP al actief, overgeslagen");
        return ESP_OK;
    }

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, CONFIG_TIMESWITCH_NTP_SERVER);
    esp_sntp_set_time_sync_notification_cb(sntp_sync_cb);
    esp_sntp_init();

    ESP_LOGI(TAG, "SNTP gestart (server: %s, tijdzone: %s)",
             CONFIG_TIMESWITCH_NTP_SERVER, CONFIG_TIMESWITCH_TIMEZONE);
    return ESP_OK;
}

bool time_sync_is_synced(void)
{
    return s_synced;
}

bool time_sync_get_localtime(struct tm *out_tm)
{
    if (!out_tm) return false;
    time_t now = time(NULL);
    localtime_r(&now, out_tm);
    return s_synced;
}

static void apply_time(const struct tm *t, const char *source)
{
    apply_timezone();

    struct tm tmp = *t;
    tmp.tm_isdst = -1;
    time_t epoch = mktime(&tmp);
    struct timeval tv = { .tv_sec = epoch };
    settimeofday(&tv, NULL);

    s_synced = true;
    ESP_LOGI(TAG, "Tijd ingesteld (%s): %04d-%02d-%02d %02d:%02d:%02d", source,
             t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);
}

void time_sync_set_from_rtc(const struct tm *t)
{
    // Geen synced_cb hier: dit IS de RTC-waarde, terugschrijven is niet nodig.
    apply_time(t, "DS1307 RTC-fallback");
}

void time_sync_set_manual(const struct tm *t)
{
    apply_time(t, "handmatig via webinterface");
    if (s_synced_cb) s_synced_cb(t);
}

void time_sync_set_synced_cb(time_sync_synced_cb_t cb)
{
    s_synced_cb = cb;
}
