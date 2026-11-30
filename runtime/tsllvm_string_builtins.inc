// Included by tsllvm_core_builtins.inc.

#define MAX_STRING_LENGTH ((1u << 29) - 24)

static tsv string_range_error(const char *message) {
  tsllvm_rt_throw_error("RangeError", 10, message, strlen(message));
  return TSV_EXCEPTION;
}

static tsstr *string_receiver(tsv self, tsv receiver) {
  if (nullish(receiver)) {
    tsstr *method = as_str(as_function(self)->name);
    PROPERTY_ERROR(ascii("String.prototype."), method,
                   ascii(" called on null or undefined"));
    return NULL;
  }
  return to_string(receiver);
}

#include "tsllvm_string_normalize.inc"

static bool numeric_argument(tsv value, double *result) {
  tsv number = tsllvm_rt_unary_plus(value);
  if (number == TSV_EXCEPTION)
    return false;
  *result = to_d(number);
  return true;
}

static double integer_or_zero(double number) {
  return isnan(number) ? 0 : trunc(number);
}

static uint32_t clamp_index(double index, uint32_t length) {
  return (uint32_t)fmin(fmax(index, 0), length);
}

static uint32_t relative_index(double index, uint32_t length) {
  return clamp_index(index < 0 ? length + index : index, length);
}

typedef enum { STRING_AT, CHAR_AT, CHAR_CODE, CODE_POINT } character_mode;

static uint32_t string_code_point(tsstr *str, uint32_t *position) {
  uint32_t first = str->units[(*position)++];
  if (first >= 0xd800 && first <= 0xdbff && *position < str->len) {
    uint32_t second = str->units[*position];
    if (second >= 0xdc00 && second <= 0xdfff) {
      (*position)++;
      return 0x10000 + ((first - 0xd800) << 10) + second - 0xdc00;
    }
  }
  return first;
}

static tsv string_character(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            character_mode mode) {
  tsstr *str = string_receiver(self, receiver);
  double index;
  if (!str || !numeric_argument(tsllvm_rt_arg(args, n, 0), &index))
    return TSV_EXCEPTION;
  index = integer_or_zero(index);
  if (mode == STRING_AT && index < 0)
    index += str->len;
  if (index < 0 || index >= str->len) {
    if (mode == CHAR_AT)
      return from_str(empty_string());
    return mode == CHAR_CODE ? from_d(NAN) : TSV_UNDEFINED;
  }
  uint32_t pos = (uint32_t)index;
  if (mode == CHAR_CODE)
    return from_d(str->units[pos]);
  if (mode == CODE_POINT)
    return from_d(string_code_point(str, &pos));
  return from_str(string_slice(str, pos, pos + 1));
}

#define CHARACTER_METHOD(name, mode)                                           \
  static tsv string_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    return string_character(self, receiver, args, n, mode);                    \
  }
CHARACTER_METHOD(at, STRING_AT)
CHARACTER_METHOD(char_at, CHAR_AT)
CHARACTER_METHOD(char_code_at, CHAR_CODE)
CHARACTER_METHOD(code_point_at, CODE_POINT)
#undef CHARACTER_METHOD

typedef enum { SLICE, SUBSTRING, SUBSTR } slice_mode;

static tsv string_range(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        slice_mode mode) {
  tsstr *str = string_receiver(self, receiver);
  double index;
  if (!str || !numeric_argument(tsllvm_rt_arg(args, n, 0), &index))
    return TSV_EXCEPTION;
  index = integer_or_zero(index);
  uint32_t start = mode == SUBSTRING ? clamp_index(index, str->len)
                                     : relative_index(index, str->len);
  uint32_t end = str->len;
  tsv argument = tsllvm_rt_arg(args, n, 1);
  if (argument != TSV_UNDEFINED) {
    if (!numeric_argument(argument, &index))
      return TSV_EXCEPTION;
    index = integer_or_zero(index);
    if (mode == SLICE)
      end = relative_index(index, str->len);
    else if (mode == SUBSTR)
      end = start + clamp_index(index, str->len - start);
    else
      end = clamp_index(index, str->len);
  }
  if (mode == SUBSTRING && end < start)
    return from_str(string_slice(str, end, start));
  return from_str(string_slice(str, start, end < start ? start : end));
}

#define RANGE_METHOD(name, mode)                                               \
  static tsv string_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    return string_range(self, receiver, args, n, mode);                        \
  }
RANGE_METHOD(range_slice, SLICE)
RANGE_METHOD(substring, SUBSTRING)
RANGE_METHOD(substr, SUBSTR)
#undef RANGE_METHOD

static bool units_at(tsstr *str, tsstr *needle, uint32_t start) {
  return needle->len <= str->len - start &&
         !memcmp(str->units + start, needle->units,
                 needle->len * sizeof(uint16_t));
}

typedef enum { INDEX, LAST_INDEX, STARTS, ENDS, INCLUDES } search_mode;

static tsv string_search(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         search_mode mode) {
  tsstr *str = string_receiver(self, receiver);
  if (!str)
    return TSV_EXCEPTION;
  tsv search = tsllvm_rt_arg(args, n, 0);
  if (mode != INDEX && mode != LAST_INDEX && is_object(search)) {
    tsv matcher = is_regexp_value(search);
    if (matcher == TSV_EXCEPTION)
      return matcher;
    if (truthy(matcher)) {
      PROPERTY_ERROR(ascii("First argument to String.prototype."),
                     as_str(as_function(self)->name),
                     ascii(" must not be a regular expression"));
      return TSV_EXCEPTION;
    }
  }
  tsstr *needle = to_string(search);
  if (!needle)
    return TSV_EXCEPTION;
  tsv argument = tsllvm_rt_arg(args, n, 1);
  double index = mode == ENDS ? str->len : 0;
  if (argument != TSV_UNDEFINED || mode == LAST_INDEX) {
    if (!numeric_argument(argument, &index))
      return TSV_EXCEPTION;
    index =
        mode == LAST_INDEX && isnan(index) ? INFINITY : integer_or_zero(index);
  }
  uint32_t start = clamp_index(index, str->len);
  if (mode == STARTS)
    return from_bool(units_at(str, needle, start));
  if (mode == ENDS)
    return from_bool(needle->len <= start &&
                     units_at(str, needle, start - needle->len));
  if (needle->len <= str->len) {
    uint32_t last = str->len - needle->len;
    if (mode == LAST_INDEX) {
      for (int64_t i = start < last ? start : last; i >= 0; i--)
        if (units_at(str, needle, (uint32_t)i))
          return from_d((double)i);
    } else {
      for (uint32_t i = start; i <= last; i++) {
        if (units_at(str, needle, i))
          return mode == INCLUDES ? TSV_TRUE : from_d(i);
      }
    }
  }
  return mode == INCLUDES ? TSV_FALSE : from_d(-1);
}

#define SEARCH_METHOD(name, mode)                                              \
  static tsv string_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    return string_search(self, receiver, args, n, mode);                       \
  }
SEARCH_METHOD(index_of, INDEX)
SEARCH_METHOD(last_index_of, LAST_INDEX)
SEARCH_METHOD(starts_with, STARTS)
SEARCH_METHOD(ends_with, ENDS)
SEARCH_METHOD(includes, INCLUDES)
#undef SEARCH_METHOD

static tsv string_concat(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  tsstr *str = string_receiver(self, receiver);
  for (uint64_t i = 0; str && i < n; i++) {
    tsstr *next = to_string(args[i]);
    str = next ? str_concat(str, next) : NULL;
  }
  return str ? from_str(str) : TSV_EXCEPTION;
}

static void fill_string(uint16_t *dest, uint32_t length, tsstr *pattern) {
  uint32_t copied = length < pattern->len ? length : pattern->len;
  memcpy(dest, pattern->units, copied * sizeof *dest);
  while (copied < length) {
    uint32_t next = length - copied < copied ? length - copied : copied;
    memcpy(dest + copied, dest, next * sizeof *dest);
    copied += next;
  }
}

static tsv string_repeat(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  tsstr *str = string_receiver(self, receiver);
  double count;
  if (!str || !numeric_argument(tsllvm_rt_arg(args, n, 0), &count))
    return TSV_EXCEPTION;
  count = integer_or_zero(count);
  if (count < 0 || isinf(count)) {
    char number[40];
    int len = num_format(count, number);
    char message[80];
    snprintf(message, sizeof message, "Invalid count value: %.*s", len, number);
    return string_range_error(message);
  }
  double length = count * str->len;
  if (length > MAX_STRING_LENGTH)
    return string_range_error("Invalid string length");
  if (!length)
    return from_str(empty_string());
  tsstr *out = str_alloc((uint32_t)length);
  fill_string(out->units, out->len, str);
  return from_str(out);
}

static tsv string_pad(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      bool start) {
  tsstr *str = string_receiver(self, receiver);
  double length;
  if (!str || !numeric_argument(tsllvm_rt_arg(args, n, 0), &length))
    return TSV_EXCEPTION;
  length = integer_or_zero(length);
  if (length <= str->len)
    return from_str(str);
  tsv argument = tsllvm_rt_arg(args, n, 1);
  tsstr *padding = argument == TSV_UNDEFINED ? ascii(" ") : to_string(argument);
  if (!padding)
    return TSV_EXCEPTION;
  if (!padding->len)
    return from_str(str);
  if (length > MAX_STRING_LENGTH)
    return string_range_error("Invalid string length");
  tsstr *out = str_alloc((uint32_t)length);
  uint32_t missing = out->len - str->len;
  memcpy(out->units + (start ? missing : 0), str->units,
         str->len * sizeof(uint16_t));
  fill_string(out->units + (start ? 0 : str->len), missing, padding);
  return from_str(out);
}

static tsv string_pad_start(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  return string_pad(self, receiver, args, n, true);
}

static tsv string_pad_end(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  return string_pad(self, receiver, args, n, false);
}

static tsv trim_string(tsv self, tsv receiver, bool start, bool end) {
  tsstr *str = string_receiver(self, receiver);
  if (!str)
    return TSV_EXCEPTION;
  uint32_t first = 0, last = str->len;
  while (start && first < last && is_js_ws(str->units[first]))
    first++;
  while (end && first < last && is_js_ws(str->units[last - 1]))
    last--;
  return from_str(string_slice(str, first, last));
}

#define TRIM_METHOD(name, start, end)                                          \
  static tsv string_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    (void)args;                                                                \
    (void)n;                                                                   \
    return trim_string(self, receiver, start, end);                            \
  }
TRIM_METHOD(trim, true, true)
TRIM_METHOD(trim_start, true, false)
TRIM_METHOD(trim_end, false, true)
#undef TRIM_METHOD

typedef struct {
  uint32_t source, count, result[3];
} case_mapping;

typedef struct {
  uint32_t first, last;
} case_range;

#include "tsllvm_unicode_case.inc"

static bool in_case_ranges(uint32_t value, const case_range *ranges, size_t n) {
  size_t left = 0, right = n;
  while (left < right) {
    size_t i = left + (right - left) / 2;
    if (value > ranges[i].last)
      left = i + 1;
    else if (value < ranges[i].first)
      right = i;
    else
      return true;
  }
  return false;
}

#define IN_CASE_RANGES(value, name)                                            \
  in_case_ranges(value, name##_ranges,                                         \
                 sizeof name##_ranges / sizeof *name##_ranges)

static const case_mapping *
find_case_mapping(uint32_t value, const case_mapping *table, size_t n) {
  size_t left = 0, right = n;
  while (left < right) {
    size_t i = left + (right - left) / 2;
    if (value > table[i].source)
      left = i + 1;
    else if (value < table[i].source)
      right = i;
    else
      return &table[i];
  }
  return NULL;
}

static bool follows_cased_letter(tsstr *str, uint32_t position) {
  while (position < str->len) {
    uint32_t next = string_code_point(str, &position);
    if (!IN_CASE_RANGES(next, case_ignorable))
      return IN_CASE_RANGES(next, cased);
  }
  return false;
}

static void emit_utf16_point(uint16_t *units, uint64_t *length,
                             uint32_t value) {
  if (value > 0xffff) {
    value -= 0x10000;
    if (units) {
      units[*length] = (uint16_t)(0xd800 + (value >> 10));
      units[*length + 1] = (uint16_t)(0xdc00 + (value & 0x3ff));
    }
    *length += 2;
  } else {
    if (units)
      units[*length] = (uint16_t)value;
    (*length)++;
  }
}

#include "tsllvm_string_from_units.inc"
#include "tsllvm_uri.c"

static uint64_t map_string_case(tsstr *str, tsstr *out, bool upper) {
  uint64_t length = 0;
  uint16_t *units = out ? out->units : NULL;
  bool before_cased = false;
  for (uint32_t position = 0; position < str->len;) {
    uint32_t value = string_code_point(str, &position);
    const case_mapping *entry =
        upper ? find_case_mapping(value, upper_case,
                                  sizeof upper_case / sizeof *upper_case)
              : find_case_mapping(value, lower_case,
                                  sizeof lower_case / sizeof *lower_case);
    if (!upper && value == 0x3a3 && before_cased &&
        !follows_cased_letter(str, position)) {
      emit_utf16_point(units, &length, 0x3c2);
    } else if (entry) {
      for (uint32_t i = 0; i < entry->count; i++)
        emit_utf16_point(units, &length, entry->result[i]);
    } else {
      emit_utf16_point(units, &length, value);
    }
    if (!upper && !IN_CASE_RANGES(value, case_ignorable))
      before_cased = IN_CASE_RANGES(value, cased);
  }
  return length;
}

static tsv string_case(tsv self, tsv receiver, bool upper) {
  tsstr *str = string_receiver(self, receiver);
  if (!str)
    return TSV_EXCEPTION;
  uint64_t length = map_string_case(str, NULL, upper);
  if (length > MAX_STRING_LENGTH)
    return string_range_error("Invalid string length");
  tsstr *out = str_alloc((uint32_t)length);
  map_string_case(str, out, upper);
  return from_str(out);
}

static tsv string_upper(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  return string_case(self, receiver, true);
}

static tsv string_lower(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  return string_case(self, receiver, false);
}
