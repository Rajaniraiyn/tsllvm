#ifndef TSLLVM_DIALECT_DYN_PRIMITIVECONSTANT_H
#define TSLLVM_DIALECT_DYN_PRIMITIVECONSTANT_H

#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm_console.h"

namespace tsllvm::dyn {

inline ts_constant primitiveConstant(mlir::Attribute attr) {
  using namespace mlir;
  if (auto s = dyn_cast_or_null<StringAttr>(attr))
    return {TS_CONSTANT_STRING, 0, s.getValue().data(), s.getValue().size()};
  if (auto b = dyn_cast_or_null<BoolAttr>(attr))
    return {TS_CONSTANT_BOOLEAN, static_cast<double>(b.getValue()), nullptr, 0};
  if (auto n = dyn_cast_or_null<FloatAttr>(attr))
    return {TS_CONSTANT_NUMBER, n.getValueAsDouble(), nullptr, 0};
  if (auto sentinel = dyn_cast_or_null<SentinelKindAttr>(attr)) {
    if (sentinel.getValue() == SentinelKind::Undefined)
      return {TS_CONSTANT_UNDEFINED, 0, nullptr, 0};
    if (sentinel.getValue() == SentinelKind::Null)
      return {TS_CONSTANT_NULL, 0, nullptr, 0};
  }
  return {};
}

} // namespace tsllvm::dyn

#endif
