// Run after mem2reg and suspension splitting. The generic function ABI stays
// boxed, and only proven ordinary values enter native SSA or typed storage.
#include "ScalarBitwise.inc"

class ScalarBindings {
public:
  ScalarBindings(MLIRContext *ctx, const LoweringFacts &facts,
                 const NativeStorage &storage, bool nativeBitwise,
                 bool nativeIndexedAccess)
      : builder(ctx), facts(facts), storage(storage),
        nativeBitwise(nativeBitwise), nativeIndexedAccess(nativeIndexedAccess) {
  }

  void rewrite(ModuleOp module, ArrayRef<dyn::UnboxScalarOp> nativeCalls,
               bool reuseWords) {
    llvm::append_range(pendingUnboxes, nativeCalls);
    module.walk([&](func::FuncOp fn) {
      for (Block &block : fn.getBody()) {
        if (block.isEntryBlock() ||
            !llvm::all_of(block.getPredecessors(), [](Block *pred) {
              return isa<cf::BranchOp, cf::CondBranchOp>(pred->getTerminator());
            }))
          continue;
        for (BlockArgument arg : block.getArguments()) {
          Type type =
              nativeBitwise && reuseWords
                  ? nativeStorageType(builder.getContext(), facts.get(arg))
                  : scalarType(facts.get(arg));
          // Even a dead predecessor must provide a well-typed operand.
          if (!type || !llvm::all_of(block.getUses(), [&](BlockOperand &edge) {
                auto branch = cast<BranchOpInterface>(edge.getOwner());
                auto operands =
                    branch.getSuccessorOperands(edge.getOperandNumber());
                ValueFacts proof = facts.get(operands[arg.getArgNumber()]);
                return type.isInteger(32)
                           ? proof.is(Kind::Number) && proof.range.has_value()
                           : scalarType(proof) == type;
              }))
            continue;
          builder.setInsertionPointToStart(&block);
          auto placeholder =
              dyn::UnboxScalarOp::create(builder, arg.getLoc(), type, arg);
          arguments.push_back({arg, placeholder});
          native.insert({arg, placeholder.getResult()});
        }
      }
    });

    SmallVector<Operation *> ops;
    module.walk([&](Operation *op) { ops.push_back(op); });
    for (Operation *op : ops)
      rewriteOperation(op);

    for (auto [arg, placeholder] : arguments) {
      Block *block = arg.getOwner();
      for (BlockOperand &edge : block->getUses()) {
        auto branch = cast<BranchOpInterface>(edge.getOwner());
        auto operands = branch.getSuccessorOperands(edge.getOperandNumber());
        unsigned index = arg.getArgNumber();
        builder.setInsertionPoint(branch);
        Value value = unbox(operands[index], placeholder.getResult().getType());
        operands.slice(index, 1).assign(value);
      }
    }

    for (dyn::UnboxScalarOp unbox : pendingUnboxes) {
      Value value = native.lookup(unbox.getValue());
      if (auto box = unbox.getValue().getDefiningOp<dyn::BoxScalarOp>())
        value = box.getValue();
      if (!value)
        continue;
      builder.setInsertionPoint(unbox);
      unbox.getResult().replaceAllUsesWith(
          convertScalar(value, unbox.getResult().getType()));
      unbox.erase();
    }
    if (reuseWords)
      for (auto conversion : pendingWordConversions)
        if (Value bits = reuseNumberWord(conversion)) {
          conversion.getResult().replaceAllUsesWith(bits);
          conversion.erase();
        }
    for (auto [arg, placeholder] : arguments)
      placeholder->dropAllReferences();
    for (Operation *op : obsolete)
      op->dropAllReferences();

    for (auto [original, scalar] : native)
      boxAtUses(original, scalar);
    for (auto [arg, placeholder] : arguments) {
      arg.setType(placeholder.getResult().getType());
      placeholder.getResult().replaceAllUsesWith(arg);
      placeholder.erase();
    }
    for (Operation *op : obsolete)
      op->erase();
    for (Operation *op : constants)
      if (op->use_empty())
        op->erase();
  }

private:
  using Kind = ValueFacts::Kind;

  void boxAtUses(Value original, Value scalar) {
    if (isa_and_nonnull<dyn::NumberOp, dyn::BoolOp>(original.getDefiningOp()))
      return;
    // Share one box per consuming block. In particular, an escaping use
    // after a loop must not normalize the loop-carried value on every trip.
    llvm::MapVector<Block *, SmallVector<OpOperand *, 2>> users;
    for (OpOperand &use : original.getUses())
      users[use.getOwner()->getBlock()].push_back(&use);

    auto nonNaN =
        finite.contains(original) ? builder.getUnitAttr() : UnitAttr{};
    for (auto &entry : users) {
      auto &uses = entry.second;
      auto first = std::min_element(
          uses.begin(), uses.end(), [](OpOperand *a, OpOperand *b) {
            return a->getOwner()->isBeforeInBlock(b->getOwner());
          });
      builder.setInsertionPoint((*first)->getOwner());
      Value boxed = dyn::BoxScalarOp::create(
          builder, original.getLoc(), original.getType(), scalar, nonNaN);
      for (OpOperand *use : uses)
        use->set(boxed);
    }
  }

  Type scalarType(ValueFacts proof) {
    if (proof.is(Kind::Number))
      return builder.getF64Type();
    if (proof.is(Kind::Boolean))
      return builder.getI1Type();
    if (proof.is(Kind::String))
      return LLVM::LLVMPointerType::get(builder.getContext());
    return {};
  }

  Value convertScalar(Value scalar, Type type) {
    Type source = scalar.getType();
    if (source == type)
      return scalar;
    if (source.isInteger(32) && type.isF64())
      return arith::SIToFPOp::create(builder, scalar.getLoc(), type, scalar);
    if (source.isF64() && type.isInteger(32))
      return arith::FPToSIOp::create(builder, scalar.getLoc(), type, scalar);
    llvm_unreachable("incompatible scalar representations");
  }

  Value unbox(Value value, Type type) {
    if (Value scalar = native.lookup(value))
      return convertScalar(scalar, type);
    if (auto box = value.getDefiningOp<dyn::BoxScalarOp>())
      return convertScalar(box.getValue(), type);
    OpBuilder::InsertionGuard guard(builder);
    Operation *op = value.getDefiningOp();
    if (auto number = dyn_cast_or_null<dyn::NumberOp>(op);
        number && (type.isF64() || type.isInteger(32))) {
      builder.setInsertionPoint(number);
      Value scalar;
      if (type.isInteger(32))
        scalar = arith::ConstantIntOp::create(
            builder, number.getLoc(),
            *exactInt32(number.getValueAttr().getValueAsDouble()), 32);
      else
        scalar = arith::ConstantOp::create(builder, number.getLoc(),
                                           number.getValueAttr());
      native.insert({value, scalar});
      constants.push_back(op);
      return scalar;
    }
    if (auto boolean = dyn_cast_or_null<dyn::BoolOp>(op);
        boolean && type.isInteger(1)) {
      builder.setInsertionPoint(boolean);
      Value scalar = arith::ConstantIntOp::create(builder, boolean.getLoc(),
                                                  boolean.getValue(), 1);
      native.insert({value, scalar});
      constants.push_back(op);
      return scalar;
    }
    if (auto string = dyn_cast_or_null<dyn::StringOp>(op);
        string && isa<LLVM::LLVMPointerType>(type)) {
      builder.setInsertionPoint(string);
      Value scalar = dyn::StringRefLiteralOp::create(
          builder, string.getLoc(), type, string.getValueAttr());
      replaceScalar(string, scalar);
      return scalar;
    }
    auto unbox =
        dyn::UnboxScalarOp::create(builder, value.getLoc(), type, value);
    pendingUnboxes.push_back(unbox);
    return unbox.getResult();
  }

  Value number(Value boxed) { return unbox(boxed, builder.getF64Type()); }

  Value lowWord(Value boxed, const ValueFacts &proof) {
    Type type = builder.getI32Type();
    if (proof.range)
      return unbox(boxed, type);
    Value value = number(boxed);
    auto conversion =
        dyn::NumberToInt32Op::create(builder, boxed.getLoc(), type, value);
    pendingWordConversions.push_back(conversion);
    return conversion.getResult();
  }

  Value floatConstant(Location loc, double value) {
    return arith::ConstantOp::create(builder, loc,
                                     builder.getF64FloatAttr(value));
  }

  Value arithmetic(Location loc, BinaryKind kind, Value lhs, Value rhs) {
    switch (kind) {
    case BinaryKind::Add:
      return arith::AddFOp::create(builder, loc, lhs, rhs);
    case BinaryKind::Sub:
      return arith::SubFOp::create(builder, loc, lhs, rhs);
    case BinaryKind::Mul:
      return arith::MulFOp::create(builder, loc, lhs, rhs);
    case BinaryKind::Div:
      return arith::DivFOp::create(builder, loc, lhs, rhs);
    default:
      llvm_unreachable("expected Number arithmetic");
    }
  }

  void replaceScalar(Operation *op, Value scalar, bool nonNaN = false) {
    Value original = op->getResult(0);
    native.insert({original, scalar});
    if (nonNaN)
      finite.insert(original);
    obsolete.push_back(op);
  }

  void replace(Operation *op, Value value) {
    op->getResult(0).replaceAllUsesWith(value);
    obsolete.push_back(op);
  }

  void rewriteOperation(Operation *op) {
    builder.setInsertionPoint(op);
    Location loc = op->getLoc();
    if (isa<dyn::BoxScalarOp>(op)) {
      constants.push_back(op);
      return;
    }
    if (Type type = storage.get(op)) {
      if (auto cell = dyn_cast<dyn::CellOp>(op)) {
        Value initial = unbox(cell.getInitial(), type);
        replace(op, dyn::NativeCellOp::create(
                        builder, loc, cell.getRef().getType(), initial));
      } else if (auto store = dyn_cast<dyn::StoreOp>(op)) {
        dyn::NativeStoreOp::create(builder, loc, unbox(store.getValue(), type),
                                   store.getRef());
        obsolete.push_back(op);
      } else if (auto load = dyn_cast<dyn::LoadOp>(op)) {
        replaceScalar(
            op, dyn::NativeLoadOp::create(builder, loc, type, load.getRef()));
      } else if (auto restore = dyn_cast<dyn::FrameRestoreOp>(op)) {
        replaceScalar(op, dyn::FrameRestoreOp::create(
                              builder, loc, type, restore.getFrame(),
                              restore.getSlotAttr(), restore.getEntryAttr()));
      } else {
        auto read = cast<dyn::CaptureOp>(op);
        replaceScalar(op, dyn::CaptureOp::create(
                              builder, loc, type, read.getFunction(),
                              read.getIndexAttr(), read.getEnvironmentAttr()));
      }
      return;
    }
    if (auto closure = dyn_cast<dyn::ClosureOp>(op)) {
      for (OpOperand &capture : closure->getOpOperands())
        if (Type type = storage.get(capture))
          capture.set(unbox(capture.get(), type));
      return;
    }
    if (auto save = dyn_cast<dyn::FrameSaveOp>(op)) {
      OpOperand &value = save->getOpOperand(1);
      if (Type type = storage.get(value))
        value.set(unbox(value.get(), type));
      return;
    }
    if (auto get = dyn_cast<dyn::ObjectGetOp>(op);
        nativeIndexedAccess && get && !get.getHintedElements() &&
        facts.hasNumberKey(op) && facts.get(get.getRight()).range) {
      Value index = unbox(get.getRight(), builder.getI32Type());
      replace(op, dyn::ObjectGetI32Op::create(builder, loc,
                                              get.getResult().getType(),
                                              get.getLeft(), index));
      return;
    }
    if (auto set = dyn_cast<dyn::ObjectSetOp>(op);
        nativeIndexedAccess && set && facts.hasNumberKey(op) &&
        facts.get(set.getKey()).range) {
      Value index = unbox(set.getKey(), builder.getI32Type());
      replace(op, dyn::ObjectSetI32Op::create(
                      builder, loc, set.getResult().getType(), set.getObject(),
                      index, set.getValue(), set.getModeAttr()));
      return;
    }
    if (auto check = dyn_cast<dyn::CheckInitOp>(op)) {
      if (facts.get(check.getValue()).isOrdinary())
        replace(op, check.getValue());
      return;
    }
    if (auto check = dyn_cast<dyn::IsExceptionOp>(op)) {
      if (facts.get(check.getValue()).isOrdinary())
        replace(op, arith::ConstantIntOp::create(builder, loc, 0, 1));
      return;
    }
    if (auto hint = dyn_cast<dyn::TypeHintOp>(op)) {
      if (facts.get(hint.getValue()).isOrdinary())
        replace(op, hint.getValue());
      return;
    }
    if (auto truthy = dyn_cast<dyn::TruthyOp>(op)) {
      auto proof = facts.get(truthy.getValue());
      if (proof.is(Kind::Boolean))
        replace(op, unbox(truthy.getValue(), builder.getI1Type()));
      else if (proof.is(Kind::String))
        replace(op, dyn::StringRefTruthyOp::create(
                        builder, loc, builder.getI1Type(),
                        unbox(truthy.getValue(), scalarType(proof))));
      else if (proof.is(Kind::Number)) {
        Value input = number(truthy.getValue());
        Value zero = floatConstant(loc, 0.0);
        replace(op, arith::CmpFOp::create(
                        builder, loc, arith::CmpFPredicate::ONE, input, zero));
      }
      return;
    }

    if (auto unary = dyn_cast<dyn::UnaryOp>(op);
        unary && nativeNumberUnary(unary.getKind()) &&
        facts.get(unary.getOperand()).is(Kind::Number)) {
      switch (unary.getKind()) {
      case UnaryKind::Tonumeric:
      case UnaryKind::Plus:
        replace(op, unary.getOperand());
        return;
      case UnaryKind::Neg:
        replaceScalar(op, arith::NegFOp::create(builder, loc,
                                                number(unary.getOperand())));
        return;
      case UnaryKind::Inc:
      case UnaryKind::Dec: {
        Value input = number(unary.getOperand());
        Value one = floatConstant(loc, 1.0);
        replaceScalar(op, arithmetic(loc,
                                     unary.getKind() == UnaryKind::Inc
                                         ? BinaryKind::Add
                                         : BinaryKind::Sub,
                                     input, one));
        return;
      }
      default:
        llvm_unreachable("expected Number unary");
      }
    }

    auto binary = dyn_cast<dyn::BinaryOp>(op);
    if (!binary && !isa<dyn::NumberSubOp>(op))
      return;
    BinaryKind kind = binary ? binary.getKind() : BinaryKind::Sub;
    auto comparison = numberComparison(kind);
    Value left = op->getOperand(0), right = op->getOperand(1);
    auto lhs = facts.get(left), rhs = facts.get(right);
    if (equalityComparison(kind) && lhs.is(Kind::String) &&
        rhs.is(Kind::String)) {
      Type type = scalarType(lhs);
      Value a = unbox(left, type), b = unbox(right, type);
      Value equal = dyn::StringRefEqualOp::create(builder, loc,
                                                  builder.getI1Type(), a, b);
      if (kind == BinaryKind::Ne || kind == BinaryKind::Sne) {
        Value one = arith::ConstantIntOp::create(builder, loc, 1, 1);
        equal = arith::XOrIOp::create(builder, loc, equal, one);
      }
      replaceScalar(op, equal);
      return;
    }
    if (!lhs.is(Kind::Number) || !rhs.is(Kind::Number))
      return;
    if (nativeBitwise && numberBitwise(kind)) {
      Value a = lowWord(left, lhs), b = lowWord(right, rhs);
      replaceScalar(op, emitNumberBitwise(builder, loc, kind, a, b), true);
      return;
    }
    if (!comparison && !nativeNumberArithmetic(kind))
      return;
    Value a = number(left), b = number(right);
    if (comparison)
      replaceScalar(op, arith::CmpFOp::create(builder, loc, *comparison, a, b));
    else
      replaceScalar(op, arithmetic(loc, kind, a, b),
                    lhs.range && rhs.range && kind != BinaryKind::Div);
  }

  OpBuilder builder;
  const LoweringFacts &facts;
  const NativeStorage &storage;
  bool nativeBitwise;
  bool nativeIndexedAccess;
  llvm::MapVector<Value, Value> native;
  llvm::DenseSet<Value> finite;
  SmallVector<std::pair<BlockArgument, dyn::UnboxScalarOp>> arguments;
  SmallVector<dyn::UnboxScalarOp> pendingUnboxes;
  SmallVector<dyn::NumberToInt32Op> pendingWordConversions;
  SmallVector<Operation *> obsolete;
  SmallVector<Operation *> constants;
};
