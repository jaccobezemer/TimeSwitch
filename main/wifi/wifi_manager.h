// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "esp_err.h"
#include <stdbool.h>

typedef enum {
    WIFI_MGR_EVENT_CONNECTED,
    WIFI_MGR_EVENT_DISCONNECTED,
    WIFI_MGR_EVENT_NO_CREDENTIALS,
    WIFI_MGR_EVENT_CONNECT_FAILED,
    WIFI_MGR_EVENT_AP_STA_CONNECTED,    // a client connected to our AP
    WIFI_MGR_EVENT_AP_STA_DISCONNECTED, // a client disconnected from our AP
} wifi_mgr_event_t;

typedef void (*wifi_mgr_callback_t)(wifi_mgr_event_t event, void *arg);

esp_err_t   wifi_manager_init(wifi_mgr_callback_t callback);
esp_err_t   wifi_manager_start(void);
esp_err_t   wifi_manager_start_ap(void);
esp_err_t   wifi_manager_stop_ap(void);
esp_err_t   wifi_manager_set_credentials(const char *ssid, const char *password);
bool        wifi_manager_is_connected(void);
const char *wifi_manager_get_ip_str(void);
