// Included after the shared locale operations.
#include "../icu/tsllvm_icu_locale_week.h"

typedef int32_t (*intl_locale_text_direction)(const char *);
typedef int32_t (*intl_locale_week)(const char *,
                                    tsllvm_icu_locale_week_info *);

tsv tsllvm_rt_intl_locale_text_info(intl_locale_text_direction direction,
                                    tsv locale) {
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  int32_t rtl = direction(tag);
  free(tag);
  if (rtl < 0)
    return range_error("ICU error");
  tsv info = tsllvm_rt_object_new();
  define(as_object(info), ascii("direction"),
         from_str(ascii(rtl ? "rtl" : "ltr")),
         WRITABLE | ENUMERABLE | CONFIGURABLE);
  return info;
}

tsv tsllvm_rt_intl_locale_week_info(intl_locale_week get_week, tsv locale) {
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  tsllvm_icu_locale_week_info week;
  int32_t valid = get_week(tag, &week);
  free(tag);
  if (!valid)
    return range_error("ICU error");
  tsv weekend = tsllvm_rt_array_new();
  for (unsigned day = 1; day <= 7; ++day) {
    if ((week.weekend & (1u << (day - 1))) &&
        tsllvm_rt_array_append(weekend, from_d(day)) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  tsv info = tsllvm_rt_object_new();
  const unsigned attrs = WRITABLE | ENUMERABLE | CONFIGURABLE;
  define(as_object(info), ascii("firstDay"), from_d(week.first_day), attrs);
  define(as_object(info), ascii("weekend"), weekend, attrs);
  return info;
}
