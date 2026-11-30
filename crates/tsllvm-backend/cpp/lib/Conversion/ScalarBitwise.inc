static Value emitNumberBitwise(OpBuilder &builder, Location loc,
                               BinaryKind kind, Value lhs, Value rhs) {
  switch (kind) {
  case BinaryKind::Bitand:
    return arith::AndIOp::create(builder, loc, lhs, rhs);
  case BinaryKind::Bitor:
    return arith::OrIOp::create(builder, loc, lhs, rhs);
  case BinaryKind::Bitxor:
    return arith::XOrIOp::create(builder, loc, lhs, rhs);
  default:
    break;
  }
  Value mask = arith::ConstantIntOp::create(builder, loc, 31, 32);
  Value shift = arith::AndIOp::create(builder, loc, rhs, mask);
  switch (kind) {
  case BinaryKind::Shl:
    return arith::ShLIOp::create(builder, loc, lhs, shift);
  case BinaryKind::Sar:
    return arith::ShRSIOp::create(builder, loc, lhs, shift);
  case BinaryKind::Shr: {
    Value bits = arith::ShRUIOp::create(builder, loc, lhs, shift);
    return arith::UIToFPOp::create(builder, loc, builder.getF64Type(), bits);
  }
  default:
    llvm_unreachable("expected Number bitwise operator");
  }
}
