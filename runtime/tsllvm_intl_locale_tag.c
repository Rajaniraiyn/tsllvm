#include "tsllvm_intl_locale_tag.h"

typedef struct {
  const uint16_t *units;
  uint32_t length;
  uint32_t next;
  uint32_t start;
  uint32_t size;
} locale_parser;

static uint16_t ascii_lower(uint16_t unit) {
  return unit >= 'A' && unit <= 'Z' ? unit + ('a' - 'A') : unit;
}

static bool is_alpha(uint16_t unit) {
  unit = ascii_lower(unit);
  return unit >= 'a' && unit <= 'z';
}

static bool is_digit(uint16_t unit) { return unit >= '0' && unit <= '9'; }

static void read_subtag(locale_parser *parser) {
  parser->start = parser->next;
  while (parser->next < parser->length && parser->units[parser->next] != '-')
    ++parser->next;
  parser->size = parser->next - parser->start;
  ++parser->next;
}

static bool finished(const locale_parser *parser) {
  return parser->start > parser->length;
}

static uint16_t unit(const locale_parser *parser, uint32_t index) {
  return ascii_lower(parser->units[parser->start + index]);
}

static bool subtag_matches(const locale_parser *parser,
                           bool (*predicate)(uint16_t)) {
  for (uint32_t i = 0; i < parser->size; ++i)
    if (!predicate(unit(parser, i)))
      return false;
  return true;
}

static bool is_variant(const locale_parser *parser) {
  return parser->size >= 5 || (parser->size == 4 && is_digit(unit(parser, 0)));
}

static bool repeated_variant(locale_parser first,
                             const locale_parser *current) {
  while (first.start < current->start) {
    if (first.size == current->size) {
      uint32_t i = 0;
      while (i < first.size && unit(&first, i) == unit(current, i))
        ++i;
      if (i == first.size)
        return true;
    }
    read_subtag(&first);
  }
  return false;
}

static bool read_language_id(locale_parser *parser) {
  if (parser->size < 2 || parser->size == 4 ||
      !subtag_matches(parser, is_alpha))
    return false;

  read_subtag(parser);
  if (parser->size == 4 && subtag_matches(parser, is_alpha))
    read_subtag(parser);
  if ((parser->size == 2 && subtag_matches(parser, is_alpha)) ||
      (parser->size == 3 && subtag_matches(parser, is_digit)))
    read_subtag(parser);
  locale_parser first_variant = *parser;
  while (is_variant(parser)) {
    if (repeated_variant(first_variant, parser))
      return false;
    read_subtag(parser);
  }
  return true;
}

static bool read_unicode_extension(locale_parser *parser) {
  uint32_t start = parser->start;
  while (parser->size >= 3)
    read_subtag(parser);
  while (parser->size == 2) {
    if (!is_alpha(unit(parser, 1)))
      return false;
    read_subtag(parser);
    while (parser->size >= 3)
      read_subtag(parser);
  }
  return parser->start != start;
}

static bool is_transformed_key(const locale_parser *parser) {
  return parser->size == 2 && is_alpha(unit(parser, 0)) &&
         is_digit(unit(parser, 1));
}

static bool read_transformed_extension(locale_parser *parser) {
  if (parser->size <= 1)
    return false;
  if (!is_transformed_key(parser) && !read_language_id(parser))
    return false;
  while (is_transformed_key(parser)) {
    read_subtag(parser);
    if (parser->size < 3)
      return false;
    while (parser->size >= 3)
      read_subtag(parser);
  }
  return true;
}

bool tsllvm_intl_is_locale_tag(const uint16_t *units, uint32_t length) {
  if (length == 0 || length == UINT32_MAX)
    return false;
  // Validate subtag widths and ASCII before interpreting their positions.
  uint32_t width = 0;
  for (uint32_t i = 0; i < length; ++i) {
    uint16_t ch = units[i];
    if (ch == '-') {
      if (width == 0)
        return false;
      width = 0;
    } else if ((!is_alpha(ch) && !is_digit(ch)) || ++width > 8) {
      return false;
    }
  }
  if (width == 0)
    return false;

  locale_parser parser = {.units = units, .length = length};
  read_subtag(&parser);
  if (!read_language_id(&parser))
    return false;

  uint64_t singletons = 0;
  while (parser.size == 1) {
    uint16_t singleton = unit(&parser, 0);
    uint32_t index =
        is_digit(singleton) ? singleton - '0' : 10 + singleton - 'a';
    uint64_t bit = UINT64_C(1) << index;
    if (singletons & bit)
      return false;
    singletons |= bit;
    read_subtag(&parser);
    switch (singleton) {
    case 'x':
      return !finished(&parser);
    case 'u':
      if (!read_unicode_extension(&parser))
        return false;
      break;
    case 't':
      if (!read_transformed_extension(&parser))
        return false;
      break;
    default:
      if (parser.size < 2)
        return false;
      while (parser.size >= 2)
        read_subtag(&parser);
    }
  }
  return finished(&parser);
}
