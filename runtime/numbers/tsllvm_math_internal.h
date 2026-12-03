#ifndef TSLLVM_MATH_INTERNAL_H
#define TSLLVM_MATH_INTERNAL_H

#include "../core/tsllvm_rt.h"

__attribute__((visibility("hidden"))) tsv math_convert_arg(const tsv *args,
                                                           uint64_t count,
                                                           uint64_t index);

#ifdef TSLLVM_CONSOLE_COMPILER
#define MATH_LINKAGE __attribute__((visibility("hidden")))
#else
#define MATH_LINKAGE
#endif
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  MATH_LINKAGE tsv tsllvm_rt_math_##name(const tsv *args, uint64_t count);
#include "../abi/tsllvm_intrinsics.def"
#undef MATH_LINKAGE

#endif
