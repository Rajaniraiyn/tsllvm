#ifndef TSLLVM_ARRAY_INTRINSIC_IDS_H
#define TSLLVM_ARRAY_INTRINSIC_IDS_H

enum {
#define ARRAY_METHOD(owner, name, arity, entry, effects) ARRAY_INTR_##name,
#include "tsllvm_intrinsics.def"
#undef ARRAY_METHOD
  ARRAY_INTR_COUNT
};

#endif
