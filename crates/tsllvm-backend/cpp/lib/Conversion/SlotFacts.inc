constexpr StringLiteral OrdinaryArgumentAttr =
    dyn::DynDialect::OrdinaryAttrHelper::getNameStr();

// Definite initialization and semantic kind are independent facts. A join
// with a TDZ or exception edge retains the kind on its ordinary-value edges.
struct ValueFacts {
  enum State : unsigned { Ordinary = 1, Hole = 2, Exception = 4 };
  enum class Kind { Any, Undefined, Null, Boolean, String, Number };

  unsigned states = 0;
  Kind kind = Kind::Any;
  // A range excludes NaN, infinities, fractional numbers and negative zero.
  std::optional<std::pair<int32_t, int32_t>> range;
  std::optional<bool> constantBoolean = std::nullopt;

  bool operator==(const ValueFacts &other) const {
    return states == other.states && kind == other.kind &&
           range == other.range && constantBoolean == other.constantBoolean;
  }

  bool isOrdinary() const { return states == Ordinary; }
  bool is(Kind expected) const { return isOrdinary() && kind == expected; }

  static ValueFacts unknown() { return {Ordinary | Hole | Exception}; }

  static ValueFacts join(const ValueFacts &a, const ValueFacts &b) {
    ValueFacts result{a.states | b.states};
    if (!(a.states & Ordinary)) {
      result.kind = b.kind;
      result.range = b.range;
      result.constantBoolean = b.constantBoolean;
    } else if (!(b.states & Ordinary)) {
      result.kind = a.kind;
      result.range = a.range;
      result.constantBoolean = a.constantBoolean;
    } else if (a.kind == b.kind) {
      result.kind = a.kind;
      if (a.constantBoolean == b.constantBoolean)
        result.constantBoolean = a.constantBoolean;
      if (a.range && b.range)
        result.range = {{std::min(a.range->first, b.range->first),
                         std::max(a.range->second, b.range->second)}};
    }
    return result;
  }

  void print(raw_ostream &os) const {
    os << states << ':' << static_cast<unsigned>(kind);
    if (range)
      os << " [" << range->first << ", " << range->second << ']';
  }
};

static Type nativeStorageType(MLIRContext *ctx, const ValueFacts &proof) {
  using Kind = ValueFacts::Kind;
  if (proof.is(Kind::Number))
    return proof.range ? Type(IntegerType::get(ctx, 32))
                       : Type(Float64Type::get(ctx));
  if (proof.is(Kind::Boolean))
    return IntegerType::get(ctx, 1);
  if (proof.is(Kind::String))
    return LLVM::LLVMPointerType::get(ctx);
  return {};
}

std::optional<int32_t> exactInt32(double value) {
  if (value >= INT32_MIN && value <= INT32_MAX && std::trunc(value) == value &&
      !(value == 0 && std::signbit(value)))
    return static_cast<int32_t>(value);
  return std::nullopt;
}

// A single classification controls the transfer and emission of native
// operations. These forms require Number inputs and have no coercion effects.
using UnaryKind = dyn::UnaryKind;

std::optional<arith::CmpFPredicate> numberComparison(BinaryKind kind) {
  using Predicate = arith::CmpFPredicate;
  switch (kind) {
  case BinaryKind::Lt:
    return Predicate::OLT;
  case BinaryKind::Le:
    return Predicate::OLE;
  case BinaryKind::Gt:
    return Predicate::OGT;
  case BinaryKind::Ge:
    return Predicate::OGE;
  case BinaryKind::Eq:
  case BinaryKind::Seq:
    return Predicate::OEQ;
  case BinaryKind::Ne:
  case BinaryKind::Sne:
    return Predicate::UNE;
  default:
    return std::nullopt;
  }
}

bool nativeNumberArithmetic(BinaryKind kind) {
  return kind == BinaryKind::Add || kind == BinaryKind::Sub ||
         kind == BinaryKind::Mul || kind == BinaryKind::Div;
}

bool numberBitwise(BinaryKind kind) {
  switch (kind) {
  case BinaryKind::Bitand:
  case BinaryKind::Bitor:
  case BinaryKind::Bitxor:
  case BinaryKind::Shl:
  case BinaryKind::Sar:
  case BinaryKind::Shr:
    return true;
  default:
    return false;
  }
}

bool equalityComparison(BinaryKind kind) {
  return kind == BinaryKind::Eq || kind == BinaryKind::Seq ||
         kind == BinaryKind::Ne || kind == BinaryKind::Sne;
}

bool nativeNumberUnary(UnaryKind kind) {
  return kind == UnaryKind::Inc || kind == UnaryKind::Dec ||
         kind == UnaryKind::Neg || kind == UnaryKind::Plus ||
         kind == UnaryKind::Tonumeric;
}

class SlotLattice : public dataflow::Lattice<ValueFacts> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SlotLattice)
  using Lattice::Lattice;
};

class SlotFacts : public dataflow::SparseForwardDataFlowAnalysis<SlotLattice> {
  using Kind = ValueFacts::Kind;

public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SlotFacts)
  SlotFacts(DataFlowSolver &solver, const BindingSlots &slots,
            const llvm::DenseSet<Operation *> &packedReads,
            const std::optional<ClosedCallInputs> &callInputs)
      : SparseForwardDataFlowAnalysis(solver), slots(slots),
        packedReads(packedReads), callInputs(callInputs) {}

  void setToEntryState(SlotLattice *lattice) override {
    ValueFacts value = ValueFacts::unknown();
    if (auto arg = dyn_cast<BlockArgument>(lattice->getAnchor());
        arg && arg.getOwner()->isEntryBlock() &&
        isa<dyn::ValueType>(arg.getType())) {
      if (auto fn = dyn_cast<func::FuncOp>(arg.getOwner()->getParentOp())) {
        value = incomingCallFacts(arg, getProgramPointBefore(arg.getOwner()))
                    .value_or(value);
        if (fn.getArgAttr(arg.getArgNumber(), OrdinaryArgumentAttr))
          value.states &= ValueFacts::Ordinary;
      }
    }
    propagateIfChanged(lattice, lattice->join(value));
  }

  LogicalResult visitOperation(Operation *op,
                               ArrayRef<const SlotLattice *> operands,
                               ArrayRef<SlotLattice *> results) override {
    if (results.size() != 1 ||
        !isa<dyn::ValueType>(op->getResult(0).getType())) {
      setAllToEntryStates(results);
      return success();
    }
    propagateIfChanged(results.front(),
                       results.front()->join(transfer(op, operands)));
    return success();
  }

private:
  std::optional<ValueFacts> incomingCallFacts(Value value,
                                              ProgramPoint *point) {
    if (!callInputs)
      return std::nullopt;
    auto sources = callInputs->lookup(value);
    if (sources.empty())
      return std::nullopt;
    ValueFacts result;
    for (OpOperand *source : sources) {
      auto proof = source
                       ? getLatticeElementFor(point, source->get())->getValue()
                       : ValueFacts{ValueFacts::Ordinary, Kind::Undefined};
      result = ValueFacts::join(result, proof);
    }
    return result;
  }

  ValueFacts loadFacts(dyn::LoadOp load) {
    const auto *slot = slots.storage(load.getRef());
    if (!slot)
      return ValueFacts::unknown();

    auto *point = getProgramPointAfter(load);
    auto read = [&](Value value) {
      return getLatticeElementFor(point, value)->getValue();
    };
    if (Value reaching = slots.reachingValue(load))
      return read(reaching);
    if (slot->opaque)
      return ValueFacts::unknown();

    Value initial = slot->initialValue();
    ValueFacts result = initial ? read(initial)
                        : slot->startsInTDZ
                            ? ValueFacts{ValueFacts::Hole}
                            : ValueFacts{ValueFacts::Ordinary, Kind::Undefined};
    for (Value store : slot->storedValues())
      result = ValueFacts::join(result, read(store));
    return result;
  }

  ValueFacts transfer(Operation *op, ArrayRef<const SlotLattice *> operands) {
    constexpr unsigned ordinary = ValueFacts::Ordinary;
    if (packedReads.contains(op))
      return {ordinary, Kind::Number, {{INT32_MIN, INT32_MAX}}};
    if (auto load = dyn_cast<dyn::LoadOp>(op))
      return loadFacts(load);
    if (isa<arith::SelectOp>(op))
      return ValueFacts::join(operands[1]->getValue(), operands[2]->getValue());
    if (isa<dyn::CaptureOp, dyn::FrameRestoreOp>(op)) {
      const auto *field = slots.getFields().lookup(op);
      if (!field || field->inputs.empty())
        return ValueFacts::unknown();
      ValueFacts result;
      for (OpOperand *input : field->inputs) {
        if (!isa<dyn::ValueType>(input->get().getType()))
          return ValueFacts::unknown();
        result = ValueFacts::join(
            result, getLatticeElementFor(getProgramPointAfter(op), input->get())
                        ->getValue());
      }
      return result;
    }
    if (auto number = dyn_cast<dyn::NumberOp>(op)) {
      if (auto value = exactInt32(number.getValueAttr().getValueAsDouble()))
        return {ordinary, Kind::Number, {{*value, *value}}};
      return {ordinary, Kind::Number};
    }
    if (auto box = dyn_cast<dyn::BoxScalarOp>(op)) {
      Type type = box.getValue().getType();
      if (type.isInteger(32))
        return {ordinary, Kind::Number, {{INT32_MIN, INT32_MAX}}};
      if (type.isF64())
        return {ordinary, Kind::Number};
      if (type.isInteger(1))
        return {ordinary, Kind::Boolean};
      return {ordinary, Kind::String};
    }
    if (isa<dyn::HoleOp>(op))
      return {ValueFacts::Hole};
    if (isa<dyn::UndefinedOp>(op))
      return {ordinary, Kind::Undefined};
    if (auto arg = dyn_cast<dyn::ArgOp>(op))
      return incomingCallFacts(arg.getResult(), getProgramPointAfter(op))
          .value_or(ValueFacts{ordinary});
    if (isa<dyn::NullOp>(op))
      return {ordinary, Kind::Null};
    if (auto boolean = dyn_cast<dyn::BoolOp>(op))
      return {ordinary, Kind::Boolean, std::nullopt, boolean.getValue()};
    if (isa<dyn::StringOp>(op))
      return {ordinary, Kind::String};
    if (isa<dyn::TypeHintOp>(op))
      return operands.front()->getValue();
    if (isa<dyn::CheckInitOp>(op)) {
      ValueFacts input = operands.front()->getValue();
      if (input.states & ValueFacts::Hole)
        input.states =
            (input.states & ~ValueFacts::Hole) | ValueFacts::Exception;
      return input;
    }

    if (isa<dyn::NumberSubOp>(op))
      return {ordinary, Kind::Number};

    if (auto binary = dyn_cast<dyn::BinaryOp>(op)) {
      auto comparison = numberComparison(binary.getKind());
      if (comparison || nativeNumberArithmetic(binary.getKind()) ||
          numberBitwise(binary.getKind())) {
        const auto &left = operands[0]->getValue();
        const auto &right = operands[1]->getValue();
        if (!left.states || !right.states)
          return {};
        if (equalityComparison(binary.getKind()) && left.is(Kind::String) &&
            right.is(Kind::String))
          return {ordinary, Kind::Boolean};
        // Arithmetic drops ranges so that loop-carried ranges never grow
        // one iteration at a time.
        if (left.is(Kind::Number) && right.is(Kind::Number)) {
          if (binary.getKind() == BinaryKind::Bitand) {
            for (const ValueFacts *mask : {&left, &right})
              if (mask->range && mask->range->first >= 0)
                return {ordinary, Kind::Number, {{0, mask->range->second}}};
          }
          if (numberBitwise(binary.getKind()) &&
              binary.getKind() != BinaryKind::Shr)
            return {ordinary, Kind::Number, {{INT32_MIN, INT32_MAX}}};
          return {ordinary, comparison ? Kind::Boolean : Kind::Number};
        }
      }
    }
    if (auto unary = dyn_cast<dyn::UnaryOp>(op);
        unary && nativeNumberUnary(unary.getKind())) {
      const auto &input = operands.front()->getValue();
      if (!input.states || input.is(Kind::Number)) {
        if (unary.getKind() == UnaryKind::Plus ||
            unary.getKind() == UnaryKind::Tonumeric)
          return input;
        return {input.states, input.kind};
      }
    }
    return ValueFacts::unknown();
  }

  const BindingSlots &slots;
  const llvm::DenseSet<Operation *> &packedReads;
  const std::optional<ClosedCallInputs> &callInputs;
};

// Snapshot operand proofs before rewriting. Later consumers query the fact
// at the original use, even if its operand has since been reboxed.
struct LoweringFacts {
  void setCallInputs(ModuleOp module) {
    callInputs.emplace(module,
                       collectPrivateCallers(module, /*includeClosed=*/true));
  }

  LogicalResult analyze(ModuleOp module, const BindingSlots &slots,
                        std::optional<SlotControlFlow> &controlFlow,
                        const llvm::DenseSet<Operation *> &packedReads = {}) {
    values.clear();
    operands.clear();
    stringOperands.clear();
    numberKeys.clear();
    literalKeys.clear();
    DataFlowSolver solver(DataFlowConfig().setInterprocedural(false));
    if (!controlFlow) {
      solver.load<dataflow::DeadCodeAnalysis>();
      solver.load<dataflow::SparseConstantPropagation>();
    }
    solver.load<SlotFacts>(slots, packedReads, callInputs);
    if (controlFlow)
      controlFlow->restore(solver);
    if (failed(solver.initializeAndRun(module)))
      return failure();
    if (!controlFlow)
      controlFlow = SlotControlFlow::record(module, solver);

    auto record = [&](Value value) {
      if (const auto *state = solver.lookupState<SlotLattice>(value);
          state && state->getValue().isOrdinary())
        values.try_emplace(value, state->getValue());
    };
    module.walk([&](Operation *op) {
      for (Value result : op->getResults())
        if (isa<dyn::ValueType>(result.getType()))
          record(result);
      for (Region &region : op->getRegions())
        for (Block &block : region)
          for (BlockArgument argument : block.getArguments())
            if (isa<dyn::ValueType>(argument.getType()))
              record(argument);

      if (auto binary = dyn_cast<dyn::BinaryOp>(op)) {
        for (Value operand : binary->getOperands())
          if (const auto *state = solver.lookupState<SlotLattice>(operand);
              state && state->getValue().is(ValueFacts::Kind::String)) {
            stringOperands.insert(op);
            break;
          }
      }
      if (isa<dyn::ObjectGetOp, dyn::ObjectSetOp>(op)) {
        Value key = op->getOperand(1);
        if (auto literal = key.getDefiningOp<dyn::StringOp>())
          literalKeys.try_emplace(op, literal.getValueAttr());
        if (const auto *state = solver.lookupState<SlotLattice>(key);
            state && state->getValue().is(ValueFacts::Kind::Number))
          numberKeys.insert(op);
      }
      if (isa<dyn::NumberPairOp>(op)) {
        auto &facts = operands[op];
        for (Value operand : op->getOperands()) {
          const auto *state = solver.lookupState<SlotLattice>(operand);
          facts.push_back(state ? state->getValue() : ValueFacts{});
        }
      }
    });
    return success();
  }

  ValueFacts get(Value value) const { return values.lookup(value); }

  bool hasStringOperand(Operation *op) const {
    return stringOperands.contains(op);
  }

  bool hasNumberKey(Operation *op) const { return numberKeys.contains(op); }
  StringAttr literalKey(Operation *op) const { return literalKeys.lookup(op); }

  ValueFacts get(Operation *op, unsigned operand) const {
    auto it = operands.find(op);
    return it == operands.end() ? ValueFacts{} : it->second[operand];
  }

private:
  std::optional<ClosedCallInputs> callInputs;
  llvm::DenseMap<Value, ValueFacts> values;
  llvm::DenseMap<Operation *, SmallVector<ValueFacts, 2>> operands;
  llvm::DenseSet<Operation *> stringOperands;
  llvm::DenseSet<Operation *> numberKeys;
  llvm::DenseMap<Operation *, StringAttr> literalKeys;
};
