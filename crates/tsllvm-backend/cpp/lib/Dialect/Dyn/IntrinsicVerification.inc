// Included by DynOps.cpp. Internal entries have a callable implementation and
// no materialized JS identity or watchpoint.

static bool isInternalIntrinsic(uint64_t id) {
  switch (id) {
#define INTERNAL(name, handler)                                                \
  case INTR_##name:                                                            \
    return true;
#include "tsllvm_intrinsics.def"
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
