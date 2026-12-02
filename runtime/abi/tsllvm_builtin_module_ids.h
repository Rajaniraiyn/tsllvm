#ifndef TSLLVM_BUILTIN_MODULE_IDS_H
#define TSLLVM_BUILTIN_MODULE_IDS_H

enum builtin_module_id {
#define BUILTIN_MODULE(name, load, mode) BUILTIN_MODULE_##name,
#include "tsllvm_intrinsics.def"
  BUILTIN_MODULE_COUNT
};

#endif
