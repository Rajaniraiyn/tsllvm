#ifndef TSLLVM_UTF8_H
#define TSLLVM_UTF8_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TSLLVM_UTF8_HIDDEN __attribute__((visibility("hidden")))

// Stream output replaces lone surrogates. JS string data can retain WTF-8.
TSLLVM_UTF8_HIDDEN size_t encode_units(const uint16_t *units, size_t length,
                                       char *bytes, bool replace_surrogates);
TSLLVM_UTF8_HIDDEN uint32_t decode_utf8_units(const uint8_t *bytes,
                                              size_t length, uint16_t *units,
                                              bool fatal_input);
TSLLVM_UTF8_HIDDEN size_t tsllvm_utf8_encoded_length(const uint16_t *units,
                                                     size_t length);
TSLLVM_UTF8_HIDDEN size_t tsllvm_utf8_encode_prefix(const uint16_t *units,
                                                    size_t length,
                                                    uint8_t *bytes,
                                                    size_t capacity,
                                                    size_t *written);

#undef TSLLVM_UTF8_HIDDEN

#endif
