#ifndef TSLLVM_ICU_LOCALE_H
#define TSLLVM_ICU_LOCALE_H

#include <stdint.h>

enum tsllvm_icu_locale_status {
  TSLLVM_ICU_LOCALE_OK,
  TSLLVM_ICU_LOCALE_INVALID,
  TSLLVM_ICU_LOCALE_ERROR,
};

enum tsllvm_locale_property {
  TSLLVM_LOCALE_BASE_NAME,
  TSLLVM_LOCALE_LANGUAGE,
  TSLLVM_LOCALE_SCRIPT,
  TSLLVM_LOCALE_REGION,
  TSLLVM_LOCALE_CALENDAR,
  TSLLVM_LOCALE_CASE_FIRST,
  TSLLVM_LOCALE_COLLATION,
  TSLLVM_LOCALE_FIRST_DAY,
  TSLLVM_LOCALE_HOUR_CYCLE,
  TSLLVM_LOCALE_NUMERIC,
  TSLLVM_LOCALE_NUMBERING_SYSTEM,
};

enum tsllvm_locale_option {
  TSLLVM_LOCALE_OPTION_LANGUAGE,
  TSLLVM_LOCALE_OPTION_SCRIPT,
  TSLLVM_LOCALE_OPTION_REGION,
  TSLLVM_LOCALE_OPTION_CALENDAR,
  TSLLVM_LOCALE_OPTION_COLLATION,
  TSLLVM_LOCALE_OPTION_FIRST_DAY,
  TSLLVM_LOCALE_OPTION_HOUR_CYCLE,
  TSLLVM_LOCALE_OPTION_CASE_FIRST,
  TSLLVM_LOCALE_OPTION_NUMERIC,
  TSLLVM_LOCALE_OPTION_NUMBERING_SYSTEM,
};

typedef struct tsllvm_icu_locale_builder tsllvm_icu_locale_builder;

tsllvm_icu_locale_builder *tsllvm_icu_locale_builder_open(const char *tag);
int32_t tsllvm_icu_locale_builder_set(tsllvm_icu_locale_builder *builder,
                                      int32_t option, const char *value);
char *tsllvm_icu_locale_builder_finish(tsllvm_icu_locale_builder *builder);
void tsllvm_icu_locale_builder_close(tsllvm_icu_locale_builder *builder);

// On success, out is an owned, nul-terminated canonical BCP 47 tag.
enum tsllvm_icu_locale_status
tsllvm_icu_locale_canonicalize(const uint16_t *input, uint32_t length,
                               char **out);

// Success returns an owned string, or NULL for an absent property.
enum tsllvm_icu_locale_status tsllvm_icu_locale_property(const uint16_t *input,
                                                         uint32_t length,
                                                         int32_t property,
                                                         char **out);

// Input is a canonical language tag. Returns an owned transformed tag.
char *tsllvm_icu_locale_transform(const char *tag, int32_t maximize);
int32_t tsllvm_icu_locale_text_direction(const char *tag);

#endif
