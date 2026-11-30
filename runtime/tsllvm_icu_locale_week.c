#include "tsllvm_icu_locale_week.h"
#include "tsllvm_icu_provider.h"

#include <unicode/ucal.h>
#include <unicode/ulocale.h>

int32_t tsllvm_icu_locale_week(const char *tag,
                               tsllvm_icu_locale_week_info *out) {
  if (!tsllvm_icu_init())
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  ULocale *locale = ulocale_openForLanguageTag(tag, -1, &status);
  if (U_FAILURE(status) || !locale) {
    ulocale_close(locale);
    return 0;
  }
  UCalendar *calendar =
      ucal_open(u"UTC", 3, ulocale_getLocaleID(locale), UCAL_DEFAULT, &status);
  ulocale_close(locale);
  if (U_FAILURE(status) || !calendar) {
    ucal_close(calendar);
    return 0;
  }

  UCalendarDaysOfWeek first =
      ucal_getAttribute(calendar, UCAL_FIRST_DAY_OF_WEEK);
  out->first_day = first == UCAL_SUNDAY ? 7 : first - UCAL_SUNDAY;
  out->weekend = 0;
  for (uint8_t day = 1; day <= 7; ++day) {
    UCalendarDaysOfWeek icu_day = day == 7 ? UCAL_SUNDAY : day + UCAL_SUNDAY;
    if (ucal_getDayOfWeekType(calendar, icu_day, &status) != UCAL_WEEKDAY)
      out->weekend |= (uint8_t)(1 << (day - 1));
  }
  ucal_close(calendar);
  return U_SUCCESS(status);
}
