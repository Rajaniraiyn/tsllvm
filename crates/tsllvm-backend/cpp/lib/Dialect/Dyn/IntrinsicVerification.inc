// Included by DynOps.cpp. Internal entries have a callable implementation and
// no materialized JS identity or watchpoint.

static bool isInternalIntrinsic(uint64_t id) {
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define INTERNAL(name, handler)                                                \
  case INTR_##name:                                                            \
    return true;
#include "tsllvm_intrinsics.def"
#undef INTERNAL
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  default:
    return false;
  }
}

static LogicalResult verifyIntrinsic(Operation *op, uint64_t id,
                                     bool requiresBinding) {
  if (id >= INTRINSIC_COUNT)
    return op->emitOpError("unknown intrinsic ID ") << id;
  if (requiresBinding && isInternalIntrinsic(id))
    return op->emitOpError("expected an intrinsic with a JavaScript binding");
  return success();
}

LogicalResult IntrinsicCallOp::verify() {
  return verifyIntrinsic(*this, getId(), false);
}

LogicalResult IntrinsicValueOp::verify() {
  return verifyIntrinsic(*this, getId(), true);
}

LogicalResult IntrinsicPristineOp::verify() {
  return verifyIntrinsic(*this, getId(), true);
}
