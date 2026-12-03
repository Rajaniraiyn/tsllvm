#ifndef TSLLVM_MATH_H
#define TSLLVM_MATH_H

#include "tsllvm_console.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Host-only evaluation of a pristine Math call on primitive constants.
ts_constant tsllvm_math_const_eval(uint64_t id,
                                   const ts_constant *TSLLVM_NULLABLE args,
                                   size_t count);

#ifdef __cplusplus
}
#endif

#endif
