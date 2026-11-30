#ifndef TSLLVM_REALM_BINDINGS_H
#define TSLLVM_REALM_BINDINGS_H

enum tsllvm_realm_binding {
#define REALM_BINDING(name) TSLLVM_REALM_##name,
#include "tsllvm_realm_bindings.def"
#undef REALM_BINDING
  TSLLVM_REALM_BINDING_COUNT,
};

#endif
