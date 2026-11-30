#include "tsllvm_icu_list.h"
#include "tsllvm_icu_provider.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/ulistformatter.h>

uint16_t *tsllvm_icu_list_en_us(const tsllvm_intl_list_item *items,
                                int32_t count, int32_t options,
                                int32_t *length) {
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
      ulistfmt_openForType("en_US", types[type], widths[style], &status);
  UFormattedList *list = ulistfmt_openResult(&status);
  ulistfmt_formatStringsToResult(formatter, strings, lengths, count, list,
                                 &status);
  free(strings);
  free(lengths);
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
  ulistfmt_close(formatter);
  return copy;
}
