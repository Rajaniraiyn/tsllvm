#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/DialectImplementation.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/ADT/TypeSwitch.h"

using namespace mlir;
using namespace tsllvm::dyn;

#include "tsllvm/Dialect/Dyn/DynOpsDialect.cpp.inc"

#include "tsllvm/Dialect/Dyn/DynEnums.cpp.inc"

#define GET_ATTRDEF_CLASSES
#include "tsllvm/Dialect/Dyn/DynAttrs.cpp.inc"

#define GET_TYPEDEF_CLASSES
#include "tsllvm/Dialect/Dyn/DynOpsTypes.cpp.inc"

void DynDialect::initialize() {
  addAttributes<
#define GET_ATTRDEF_LIST
#include "tsllvm/Dialect/Dyn/DynAttrs.cpp.inc"
      >();
  addOperations<
#define GET_OP_LIST
#include "tsllvm/Dialect/Dyn/DynOps.cpp.inc"
      >();
  addTypes<
#define GET_TYPEDEF_LIST
#include "tsllvm/Dialect/Dyn/DynOpsTypes.cpp.inc"
      >();
}

Operation *DynDialect::materializeConstant(OpBuilder &builder, Attribute value,
                                           Type type, Location loc) {
  if (type.isInteger(1) && isa<BoolAttr>(value))
    return arith::ConstantOp::create(builder, loc, type, cast<BoolAttr>(value));

  if (!isa<ValueType>(type))
    return nullptr;
  if (auto sentinel = dyn_cast<SentinelKindAttr>(value)) {
    switch (sentinel.getValue()) {
    case SentinelKind::Undefined:
      return UndefinedOp::create(builder, loc, type);
    case SentinelKind::Null:
      return NullOp::create(builder, loc, type);
    case SentinelKind::Hole:
      return HoleOp::create(builder, loc, type);
    }
  }
  if (auto boolean = dyn_cast<BoolAttr>(value))
    return BoolOp::create(builder, loc, type, boolean);
  if (auto number = dyn_cast<FloatAttr>(value);
      number && number.getType().isF64())
    return NumberOp::create(builder, loc, type, number);
  if (auto string = dyn_cast<StringAttr>(value))
    return StringOp::create(builder, loc, type, string);
  return nullptr;
}
