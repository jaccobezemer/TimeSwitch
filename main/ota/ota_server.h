// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "esp_err.h"

esp_err_t ota_server_start(void);
int       ota_get_progress(void);
void      ws_broadcast_relay_state(void);
