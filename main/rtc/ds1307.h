#ifndef DS1307_H
#define DS1307_H

#include <stdbool.h>
#include <time.h>
#include "driver/i2c_master.h"

// Voegt de DS1307 toe als device op een reeds bestaande I2C-bus.
// Retourneert false als de chip niet reageert (RTC-module niet aangesloten).
bool ds1307_init(i2c_master_bus_handle_t bus);
bool ds1307_is_present(void);

bool ds1307_get_time(struct tm *out_tm);
bool ds1307_set_time(const struct tm *t);

#endif // DS1307_H
