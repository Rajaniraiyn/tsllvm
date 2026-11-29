#include "tsllvm/Dialect/Dyn/DynOps.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/OpImplementation.h"
#include "llvm/ADT/STLExtras.h"

using namespace mlir;
using namespace tsllvm::dyn;

#define GET_OP_CLASSES
#include "tsllvm/Dialect/Dyn/DynOps.cpp.inc"

static constexpr llvm::StringLiteral kBinaryKinds[] = {
    "add",    "sub",   "mul",    "div", "mod", "exp", "lt",
    "gt",     "le",    "ge",     "eq",  "ne",  "seq", "sne",
    "bitand", "bitor", "bitxor", "shl", "sar", "shr"};

static constexpr llvm::StringLiteral kUnaryKinds[] = {
    "neg", "plus", "not", "bitnot", "typeof", "tonumeric", "tostring"};

LogicalResult BinaryOp::verify() {
  if (!llvm::is_contained(kBinaryKinds, getKind()))
    return emitOpError("unknown binary operator '") << getKind() << "'";
  return success();
}

LogicalResult UnaryOp::verify() {
  if (!llvm::is_contained(kUnaryKinds, getKind()))
    return emitOpError("unknown unary operator '") << getKind() << "'";
  return success();
}
