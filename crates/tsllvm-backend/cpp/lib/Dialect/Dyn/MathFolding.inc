// Included by DynOps.cpp. A Math intrinsic call already represents the
// pristine branch, so replacing it keeps argument evaluation and lookup guards.
OpFoldResult IntrinsicCallOp::fold(FoldAdaptor adaptor) {
  if (getId() < INTR_Math_abs || getId() >= INTRINSIC_COUNT ||
      getId() == INTR_Math_random)
    return {};
  SmallVector<ts_constant> args;
  for (Attribute operand : adaptor.getArgs()) {
    ts_constant constant = primitiveConstant(operand);
    if (constant.kind == TS_CONSTANT_INVALID)
      return {};
    args.push_back(constant);
  }
  ts_constant result =
      tsllvm_math_const_eval(getId(), args.data(), args.size());
  if (result.kind != TS_CONSTANT_NUMBER)
    return {};
  return FloatAttr::get(Float64Type::get(getContext()), result.number);
}
