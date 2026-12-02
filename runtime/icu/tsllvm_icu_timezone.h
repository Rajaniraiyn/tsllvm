#ifndef TSLLVM_ICU_TIMEZONE_H
#define TSLLVM_ICU_TIMEZONE_H

#include <stdint.h>

#define TSLLVM_DATE_ZONE_CAPACITY 64

// Positive length for a resolved zone, zero for invalid input, -1 for ICU
// errors.
int32_t
tsllvm_icu_resolve_date_zone(const uint16_t *name, uint32_t length,
                             uint16_t resolved[TSLLVM_DATE_ZONE_CAPACITY]);

#endif
