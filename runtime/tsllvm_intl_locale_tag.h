#ifndef TSLLVM_INTL_LOCALE_TAG_H
#define TSLLVM_INTL_LOCALE_TAG_H

#include <stdbool.h>
#include <stdint.h>

// ECMA-402 Unicode locale identifier grammar over length-delimited UTF-16.
bool tsllvm_intl_is_locale_tag(const uint16_t *units, uint32_t length);

#endif
