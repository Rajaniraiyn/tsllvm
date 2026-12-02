// Clang expands the manifest into just the rows used by the frontend.
#define CONSOLE_METHOD(name, kind, keyword)                                    \
  RECORD_CONSOLE_METHOD(name, kind, keyword)
#include "tsllvm_console_methods.def"
#define CONSOLE(name, formatter, args, effects, specialization)                \
  RECORD_CONSOLE(name, formatter, args)
#define CONSTRUCTOR(name, arity, handler, construct, effects)                  \
  RECORD_CONSTRUCTOR(name, effects)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  RECORD_MATH_METHOD(name, arity, policy)
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  RECORD_GLOBAL_METHOD(owner, name)
#define INTERNAL(name, handler) RECORD_INTERNAL(name)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define ERROR_CONSTRUCTOR(name, kind) RECORD_ERROR(name)
#define NAMESPACE(name, ...) RECORD_GLOBAL(name)
#define NUMBER_GLOBAL(name, ...) RECORD_GLOBAL(name)
#define REALM_VALUE(name, ...) RECORD_GLOBAL(name)
#define OPTIONAL_REALM_VALUE(name, ...) RECORD_GLOBAL(name)
#define REALM_ACCESSOR(name, ...) RECORD_GLOBAL(name)
#define ASYNC_CONSTRUCTOR(name, ...) RECORD_ASYNC(name)
#define ASYNC_FUNCTION(name, ...) RECORD_ASYNC(name)
#define TIMER_FUNCTION(name, ...) RECORD_ASYNC(name)
#define ASYNC_VALUE(name, ...) RECORD_ASYNC(name)
#define BUILTIN_MODULE(name, load, mode) RECORD_MODULE(name, mode, #name)
#define BUILTIN_MODULE_PATH(name, load, mode, path)                            \
  RECORD_MODULE(name, mode, path)
#define BUILTIN_EXPORTS(...) RECORD_EXPORTS(__VA_ARGS__)
#include "tsllvm_intrinsics.def"
#undef CONSOLE
#undef CONSTRUCTOR
#undef MATH_METHOD
#undef GLOBAL_METHOD
#undef INTERNAL
#undef METHOD
#undef ALIAS
#undef WELL_KNOWN
#undef ERROR_CONSTRUCTOR
#undef NAMESPACE
#undef NUMBER_GLOBAL
#undef REALM_VALUE
#undef OPTIONAL_REALM_VALUE
#undef REALM_ACCESSOR
#undef ASYNC_CONSTRUCTOR
#undef ASYNC_FUNCTION
#undef TIMER_FUNCTION
#undef ASYNC_VALUE
#undef BUILTIN_MODULE
#undef BUILTIN_MODULE_PATH
#undef BUILTIN_EXPORTS

#define ARRAY_METHOD(owner, name, arity, entry, effects)                       \
  RECORD_ARRAY(owner, name)
#include "tsllvm_intrinsics.def"
#undef ARRAY_METHOD
