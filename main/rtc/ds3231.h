// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef DS3231_H
#define DS3231_H

#include <stdbool.h>
#include <time.h>
#include "driver/i2c_master.h"

bool ds3231_init(i2c_master_bus_handle_t bus);
bool ds3231_is_present(void);
bool ds3231_was_halted(void);
bool ds3231_time_is_plausible(const struct tm *t);
bool ds3231_get_time(struct tm *out_tm);
bool ds3231_set_time(const struct tm *t);

#endif // DS3231_H
