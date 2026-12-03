#ifndef TSLLVM_CONSOLE_H
#define TSLLVM_CONSOLE_H

#include "tsllvm_nullability.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum ts_console_method {
#define CONSOLE_METHOD(name, kind, keyword) TS_CONSOLE_##name,
#include "tsllvm_console_methods.def"
};

enum ts_constant_kind {
  TS_CONSTANT_INVALID,
  TS_CONSTANT_UNDEFINED,
  TS_CONSTANT_NULL,
  TS_CONSTANT_BOOLEAN,
  TS_CONSTANT_NUMBER,
  TS_CONSTANT_STRING,
};

typedef struct {
  enum ts_constant_kind kind;
  double number;
  const char *TSLLVM_NULLABLE bytes;
  size_t len;
} ts_constant;

// Host-only entry points. Returned string data and formatted bytes belong to
// the caller (free). A null formatted buffer means the call emits no line.
ts_constant tsllvm_const_eval(const char *TSLLVM_NONNULL op, ts_constant lhs,
                              ts_constant rhs) __attribute__((nonnull(1)));
char *TSLLVM_NULLABLE tsllvm_console_format(
    enum ts_console_method method, const ts_constant *TSLLVM_NULLABLE args,
    size_t count, size_t *TSLLVM_NONNULL len) __attribute__((nonnull(4)));

#ifdef __cplusplus
}
#endif

#endif
