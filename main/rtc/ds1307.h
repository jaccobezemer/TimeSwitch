// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef DS1307_H
#define DS1307_H

#include <stdbool.h>
#include <time.h>
#include "driver/i2c_master.h"

// Voegt de DS1307 toe als device op een reeds bestaande I2C-bus.
// Retourneert false als de chip niet reageert (RTC-module niet aangesloten).
bool ds1307_init(i2c_master_bus_handle_t bus);
bool ds1307_is_present(void);

// True als de CH-bit (clock halt) gezet was bij init — wijst op verlies van
// zowel VCC als backup-batterij (lege/ontbrekende batterij).
bool ds1307_was_halted(void);

// Plausibiliteitscheck op een gelezen tm-struct (jaar/maand/dag/tijd binnen
// redelijke grenzen). Vangt een lege batterij of nooit-ingestelde chip op,
// die vaak een onzinnig jaar (bv. 2000) opleveren.
bool ds1307_time_is_plausible(const struct tm *t);

bool ds1307_get_time(struct tm *out_tm);
bool ds1307_set_time(const struct tm *t);

#endif // DS1307_H
