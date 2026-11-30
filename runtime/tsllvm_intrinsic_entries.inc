// Native entries for compiled calls. Materialized functions use the same
// implementations through the receiver-aware JS calling convention.
#define DIRECT_ENTRY(name, call)                                               \
  tsv tsllvm_rt_builtin_##name(const tsv *args, uint64_t count) { return call; }
#define CALL_BUILTIN(handler)                                                  \
  handler(TSV_UNDEFINED, TSV_UNDEFINED, args, count, TSV_UNDEFINED)
#define CONSOLE(name, formatter, args_policy, effects, specialization)         \
  DIRECT_ENTRY(name, dispatch_console(TS_CONSOLE_##formatter, args, count))
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  DIRECT_ENTRY(name, CALL_BUILTIN(handler))
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  DIRECT_ENTRY(owner##_##name, CALL_BUILTIN(handler))
#define INTERNAL(name, handler) DIRECT_ENTRY(name, handler(args, count))
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef INTERNAL
#undef GLOBAL_METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef CALL_BUILTIN
#undef DIRECT_ENTRY
