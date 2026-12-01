#ifndef TSLLVM_ICU_LOCALE_INFO_H
#define TSLLVM_ICU_LOCALE_INFO_H

#include <stdint.h>

enum tsllvm_locale_info_query {
  TSLLVM_LOCALE_CALENDARS,
  TSLLVM_LOCALE_COLLATIONS,
  TSLLVM_LOCALE_HOUR_CYCLES,
  TSLLVM_LOCALE_NUMBERING_SYSTEMS,
  TSLLVM_LOCALE_TIME_ZONES,
};

enum {
  TSLLVM_LOCALE_VALUES_ERROR = -1,
  TSLLVM_LOCALE_VALUES_UNDEFINED = -2,
};

// A nonnegative return gives the count of separately owned ASCII strings.
int32_t tsllvm_icu_locale_values(const uint16_t *tag, uint32_t length,
                                 int32_t query, char ***values);

#endif
