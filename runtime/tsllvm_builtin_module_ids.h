#ifndef TSLLVM_BUILTIN_MODULE_IDS_H
#define TSLLVM_BUILTIN_MODULE_IDS_H

enum builtin_module_id {
#define BUILTIN_MODULE(name, load, mode) BUILTIN_MODULE_##name,
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef BUILTIN_MODULE
  BUILTIN_MODULE_COUNT
};

#endif
