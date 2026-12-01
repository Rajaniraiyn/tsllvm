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
// Every i32-to-f64 conversion is exact, including the unsigned form used
// for >>>. ToInt32 only needs the low word in either case.
static Value exactNumberWord(Value number) {
  Operation *op = number.getDefiningOp();
  if (!isa_and_nonnull<arith::SIToFPOp, arith::UIToFPOp>(op))
    return {};
  Value bits = op->getOperand(0);
  return bits.getType().isInteger(32) ? bits : Value{};
}

static Value reuseNumberWord(dyn::NumberToInt32Op conversion) {
  Value number = conversion.getNumber();
  if (Value bits = exactNumberWord(number))
    return bits;

  Operation *op = number.getDefiningOp();
  if (!isa_and_nonnull<arith::AddFOp, arith::SubFOp>(op))
    return {};
  Value lhs = exactNumberWord(op->getOperand(0));
  Value rhs = exactNumberWord(op->getOperand(1));
  if (!lhs || !rhs)
    return {};

  // Two signed or unsigned words add or subtract exactly in f64. The
  // observable conversion then reduces that exact result modulo 2^32.
  OpBuilder builder(conversion);
  if (isa<arith::AddFOp>(op))
    return arith::AddIOp::create(builder, conversion.getLoc(), lhs, rhs);
  return arith::SubIOp::create(builder, conversion.getLoc(), lhs, rhs);
}
