#include "tsllvm_icu_timezone.h"
#include "tsllvm_icu_provider.h"

#include <stdbool.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/uenum.h>

static int32_t offset_zone(const uint16_t *name, uint32_t length,
                           uint16_t *resolved) {
  if ((length != 3 && length != 5 && length != 6) ||
      (name[0] != '+' && name[0] != '-' && name[0] != 0x2212))
    return 0;
  if (name[1] < '0' || name[1] > '2' || name[2] < '0' || name[2] > '9' ||
      (name[1] == '2' && name[2] > '3') || (length == 6 && name[3] != ':'))
    return 0;
  uint16_t m0 = length == 3 ? '0' : name[length - 2];
  uint16_t m1 = length == 3 ? '0' : name[length - 1];
  if (m0 < '0' || m0 > '5' || m1 < '0' || m1 > '9')
    return 0;
  uint16_t offset[] = {
      'G', 'M', 'T', name[0] == '+' ? '+' : '-', name[1], name[2], ':', m0, m1};
  memcpy(resolved, offset, sizeof offset);
  return sizeof offset / sizeof *offset;
}

static uint16_t fold_ascii(uint16_t ch) {
  return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static bool same_zone(const uint16_t *name, const char *candidate,
                      uint32_t length) {
  for (uint32_t i = 0; i < length; ++i)
    if (fold_ascii(name[i]) != fold_ascii((unsigned char)candidate[i]))
      return false;
  return true;
}

int32_t
tsllvm_icu_resolve_date_zone(const uint16_t *name, uint32_t length,
                             uint16_t resolved[TSLLVM_DATE_ZONE_CAPACITY]) {
  if (length == 0 || length > TSLLVM_DATE_ZONE_CAPACITY)
    return 0;
  int32_t offset = offset_zone(name, length, resolved);
  if (offset)
    return offset;
  static const char *const utc_aliases[] = {
      "UTC", "GMT", "GMT0", "GMT+0", "GMT-0", "Etc/UTC", "Etc/GMT", "Etc/UCT"};
  for (size_t i = 0; i < sizeof utc_aliases / sizeof *utc_aliases; ++i) {
    if (strlen(utc_aliases[i]) == length &&
        same_zone(name, utc_aliases[i], length)) {
      memcpy(resolved, u"UTC", 3 * sizeof *resolved);
      return 3;
    }
  }
  if (!tsllvm_icu_init())
    return -1;
  UErrorCode status = U_ZERO_ERROR;
  UEnumeration *zones = ucal_openTimeZones(&status);
  const char *candidate;
  int32_t size;
  int32_t found = 0;
  while ((candidate = uenum_next(zones, &size, &status))) {
    if ((uint32_t)size != length || !same_zone(name, candidate, length) ||
        strcmp(candidate, "Etc/Unknown") == 0 ||
        strcmp(candidate, "Factory") == 0)
      continue;
    for (int32_t i = 0; i < size; ++i)
      resolved[i] = (unsigned char)candidate[i];
    found = size;
    break;
  }
  uenum_close(zones);
  return U_FAILURE(status) ? -1 : found;
}
