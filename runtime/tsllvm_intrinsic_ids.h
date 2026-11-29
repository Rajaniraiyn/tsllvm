#ifndef TSLLVM_INTRINSIC_IDS_H
#define TSLLVM_INTRINSIC_IDS_H

// Registry IDs are shared by the frontend and the runtime.
enum intrinsic_id {
#define CONSOLE(js_name, method, args, effects, specialization) INTR_##js_name,
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  INTR_##name,
#define MATH_METHOD(name, arity, policy, entry, llvm) INTR_Math_##name,
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  INTR_##owner##_##name,
#define INTERNAL(name, handler) INTR_##name,
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef INTERNAL
#undef GLOBAL_METHOD
#undef MATH_METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  INTRINSIC_COUNT
};

#endif
