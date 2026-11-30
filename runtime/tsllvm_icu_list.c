#include "tsllvm_icu_list.h"
#include "tsllvm_icu_provider.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/ulistformatter.h>

static UFormattedList *format_list(const char *locale,
                                   const tsllvm_intl_list_item *items,
                                   int32_t count, int32_t options) {
  static const UListFormatterType types[] = {
      ULISTFMT_TYPE_AND, ULISTFMT_TYPE_OR, ULISTFMT_TYPE_UNITS};
  static const UListFormatterWidth widths[] = {
      ULISTFMT_WIDTH_WIDE, ULISTFMT_WIDTH_SHORT, ULISTFMT_WIDTH_NARROW};
  unsigned type = options & 3, style = (options >> 2) & 3;
  if (type >= sizeof types / sizeof *types ||
      style >= sizeof widths / sizeof *widths || !tsllvm_icu_init())
    return NULL;
  const UChar **strings = malloc((size_t)count * sizeof *strings);
  int32_t *lengths = malloc((size_t)count * sizeof *lengths);
  if (!strings || !lengths) {
    free(strings);
    free(lengths);
    return NULL;
  }
  for (int32_t i = 0; i < count; ++i) {
    strings[i] = items[i].units;
    lengths[i] = items[i].length;
  }

  UErrorCode status = U_ZERO_ERROR;
  UListFormatter *formatter =
      ulistfmt_openForType(locale, types[type], widths[style], &status);
  UFormattedList *list = ulistfmt_openResult(&status);
  ulistfmt_formatStringsToResult(formatter, strings, lengths, count, list,
                                 &status);
  free(strings);
  free(lengths);
  ulistfmt_close(formatter);
  if (U_FAILURE(status)) {
    ulistfmt_closeResult(list);
    return NULL;
  }
  return list;
}

uint16_t *tsllvm_icu_list_at_locale(const char *locale,
                                    const tsllvm_intl_list_item *items,
                                    int32_t count, int32_t options,
                                    int32_t *length) {
  UFormattedList *list = format_list(locale, items, count, options);
  if (!list)
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  const UFormattedValue *formatted = ulistfmt_resultAsValue(list, &status);
  const UChar *text = ufmtval_getString(formatted, length, &status);
  uint16_t *copy = NULL;
  if (U_SUCCESS(status) && *length > 0) {
    size_t size = (size_t)*length * sizeof *copy;
    copy = malloc(size);
    if (copy)
      memcpy(copy, text, size);
  }
  ulistfmt_closeResult(list);
  return copy;
}

uint16_t *tsllvm_icu_list_en_us(const tsllvm_intl_list_item *items,
                                int32_t count, int32_t options,
                                int32_t *length) {
  return tsllvm_icu_list_at_locale("en_US", items, count, options, length);
}

int32_t tsllvm_icu_list_parts_at_locale(const char *locale,
                                        const tsllvm_intl_list_item *items,
                                        int32_t count, int32_t options,
                                        tsllvm_intl_list_part add_part,
                                        void *result) {
  UFormattedList *list = format_list(locale, items, count, options);
  if (!list)
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  const UFormattedValue *value = ulistfmt_resultAsValue(list, &status);
  const UChar *units = ufmtval_getString(value, NULL, &status);
  UConstrainedFieldPosition *position = ucfpos_open(&status);
  ucfpos_constrainCategory(position, UFIELD_CATEGORY_LIST, &status);
  int32_t success = 1;
  while (ufmtval_nextPosition(value, position, &status) && U_SUCCESS(status)) {
    int32_t start, end;
    ucfpos_getIndexes(position, &start, &end, &status);
    int32_t field = ucfpos_getField(position, &status);
    if (U_FAILURE(status) || !add_part(result, units + start, end - start,
                                       field == ULISTFMT_ELEMENT_FIELD)) {
      success = 0;
      break;
    }
  }
  ucfpos_close(position);
  ulistfmt_closeResult(list);
  return success && U_SUCCESS(status);
}

int32_t tsllvm_icu_list_parts_en_us(const tsllvm_intl_list_item *items,
                                    int32_t count, int32_t options,
                                    tsllvm_intl_list_part add_part,
                                    void *result) {
  return tsllvm_icu_list_parts_at_locale("en_US", items, count, options,
                                         add_part, result);
}
