// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef RTC_H
#define RTC_H

#include "sdkconfig.h"

#ifdef CONFIG_TIMESWITCH_RTC_DS3231
  #include "ds3231.h"
  #define rtc_init              ds3231_init
  #define rtc_is_present        ds3231_is_present
  #define rtc_was_halted        ds3231_was_halted
  #define rtc_time_is_plausible ds3231_time_is_plausible
  #define rtc_get_time          ds3231_get_time
  #define rtc_set_time          ds3231_set_time
  #define RTC_NAME              "DS3231"
#else
  #include "ds1307.h"
  #define rtc_init              ds1307_init
  #define rtc_is_present        ds1307_is_present
  #define rtc_was_halted        ds1307_was_halted
  #define rtc_time_is_plausible ds1307_time_is_plausible
  #define rtc_get_time          ds1307_get_time
  #define rtc_set_time          ds1307_set_time
  #define RTC_NAME              "DS1307"
#endif

#endif // RTC_H
