// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

// Aangeroepen telkens als de tijd via NTP gesynchroniseerd is (bv. om een RTC bij te werken).
typedef void (*time_sync_synced_cb_t)(const struct tm *t);

esp_err_t time_sync_init(void);
bool      time_sync_is_synced(void);
bool      time_sync_get_localtime(struct tm *out_tm);

// Stelt de systeemtijd in vanaf een externe bron (bv. een DS1307 RTC) als fallback
// wanneer er geen WiFi/NTP beschikbaar is. Markeert de tijd als "synced" zodat het
// schema kan draaien, maar dit is geen vervanging voor een echte NTP-sync.
void      time_sync_set_from_rtc(const struct tm *t);

// Stelt de systeemtijd handmatig in (via de webinterface). Triggert de
// synced-callback zodat bv. de DS1307 met deze waarde wordt bijgewerkt.
void      time_sync_set_manual(const struct tm *t);

void      time_sync_set_synced_cb(time_sync_synced_cb_t cb);
