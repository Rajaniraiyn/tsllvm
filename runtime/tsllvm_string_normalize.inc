// Included by tsllvm_string_builtins.inc after the generic receiver coercion.
#ifndef TSLLVM_CONSOLE_COMPILER
#if defined(TSLLVM_PRECOMPILED_RUNTIME)
#include "tsllvm_normalize.h"
#define NORMALIZATION_AVAILABLE() (tsllvm_normalize_utf16 != NULL)
#else
#include "tsllvm_normalize.c"
#define NORMALIZATION_AVAILABLE() RT_LINKED(TSLLVM_LINK_NORMALIZATION)
#endif

static tsv string_normalize(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            tsv new_target) {
  (void)new_target;
  tsstr *string = string_receiver(self, receiver);
  if (!string)
    return TSV_EXCEPTION;
  tsv argument = tsllvm_rt_arg(args, n, 0);
  enum tsllvm_normalization_form form = TSLLVM_NFC;
  if (argument != TSV_UNDEFINED) {
    tsstr *name = to_string(argument);
    if (!name)
      return TSV_EXCEPTION;
    if (str_eq(name, ascii("NFC")))
      form = TSLLVM_NFC;
    else if (str_eq(name, ascii("NFD")))
      form = TSLLVM_NFD;
    else if (str_eq(name, ascii("NFKC")))
      form = TSLLVM_NFKC;
    else if (str_eq(name, ascii("NFKD")))
      form = TSLLVM_NFKD;
    else
      return string_range_error(
          "The normalization form should be one of NFC, NFD, NFKC, NFKD.");
  }

  bool ascii_only = true;
  for (uint32_t i = 0; i < string->len && ascii_only; ++i)
    ascii_only = string->units[i] < 0x80;
  if (ascii_only)
    return from_str(string);

  uint16_t *output;
  uint32_t length;
  if (!tsllvm_normalize_utf16(string->units, string->len, form,
                              MAX_STRING_LENGTH, &output, &length))
    return string_range_error("Invalid string length");
  tsstr *result = str_alloc(length);
  memcpy(result->units, output, (size_t)length * sizeof(*output));
  free(output);
  return from_str(result);
}
#endif
