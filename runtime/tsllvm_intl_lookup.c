#include "tsllvm_intl_lookup.h"

#include <stdlib.h>
#include <string.h>

static const char *find_locale(const char *tag, const char *const *available,
                               size_t count) {
  size_t low = 0, high = count;
  while (low < high) {
    size_t mid = low + (high - low) / 2;
    int order = strcmp(tag, available[mid]);
    if (order == 0)
      return available[mid];
    if (order < 0)
      high = mid;
    else
      low = mid + 1;
  }
  return NULL;
}

static const char *match_prefix(char *candidate, const char *const *available,
                                size_t count) {
  for (;;) {
    const char *matched = find_locale(candidate, available, count);
    if (matched)
      return matched;
    char *separator = strrchr(candidate, '-');
    if (!separator)
      return NULL;
    // A singleton stays attached to the subtag it introduces.
    if (separator - candidate >= 2 && separator[-2] == '-')
      separator -= 2;
    *separator = '\0';
  }
}

static void unicode_extension(const char *tag, const char **start,
                              const char **end) {
  const char *extension = strstr(tag, "-u-");
  const char *private_use = strstr(tag, "-x-");
  if (!extension || (private_use && private_use < extension))
    return;

  *start = extension;
  const char *next = extension + 3;
  for (;;) {
    const char *separator = strchr(next, '-');
    if (!separator) {
      *end = next + strlen(next);
      return;
    }
    if (separator == next + 1) {
      *end = next - 1;
      return;
    }
    next = separator + 1;
  }
}

bool tsllvm_intl_lookup(const char *const *available, size_t available_count,
                        const char *const *requested, size_t requested_count,
                        tsllvm_intl_locale_match *match) {
  *match = (tsllvm_intl_locale_match){0};
  for (size_t index = 0; index < requested_count; ++index) {
    const char *tag = requested[index];
    const char *start = NULL, *end = NULL;
    unicode_extension(tag, &start, &end);
    size_t length = strlen(tag);
    size_t extension_length = start ? (size_t)(end - start) : 0;
    char *candidate = malloc(length - extension_length + 1);
    if (!candidate)
      return false;
    if (start) {
      size_t prefix = (size_t)(start - tag);
      memcpy(candidate, tag, prefix);
      memcpy(candidate + prefix, end, length - prefix - extension_length + 1);
    } else {
      memcpy(candidate, tag, length + 1);
    }

    const char *locale = match_prefix(candidate, available, available_count);
    free(candidate);
    if (locale) {
      *match = (tsllvm_intl_locale_match){locale, start, extension_length};
      return true;
    }
  }
  return true;
}

static const char *subtag_end(const char *start, const char *end) {
  const char *dash = memchr(start, '-', (size_t)(end - start));
  return dash ? dash : end;
}

const char *tsllvm_intl_lookup_keyword(const tsllvm_intl_locale_match *match,
                                       const char key[2], size_t *length) {
  *length = 0;
  if (!match->extension)
    return NULL;
  const char *end = match->extension + match->extension_length;
  const char *at = match->extension + 3;
  while (at < end) {
    const char *next = subtag_end(at, end);
    if (next - at == 2 && memcmp(at, key, 2) == 0) {
      const char *value = next < end ? next + 1 : end;
      for (at = value; at < end; at = next + (next < end)) {
        next = subtag_end(at, end);
        if (next - at == 2)
          break;
        *length = (size_t)(next - value);
      }
      return value;
    }
    at = next + (next < end);
  }
  return NULL;
}
