// Facts about promoted slots are facts about their reaching SSA values.
struct ValueFacts {
  enum class Kind {
    Bottom,
    Hole,
    Undefined,
    Null,
    Boolean,
    String,
    Number,
    Initialized,
    Unknown
  };
  Kind kind = Kind::Bottom;
  // A range excludes NaN, infinities, fractional numbers and negative zero.
  std::optional<std::pair<int32_t, int32_t>> range;

  bool operator==(const ValueFacts &other) const {
    return kind == other.kind && range == other.range;
  }

  bool isInitialized() const {
    return kind != Kind::Bottom && kind != Kind::Hole && kind != Kind::Unknown;
  }

  static ValueFacts join(const ValueFacts &a, const ValueFacts &b) {
    if (a.kind == Kind::Bottom)
      return b;
    if (b.kind == Kind::Bottom)
      return a;
    if (a.kind != b.kind)
      return {a.isInitialized() && b.isInitialized() ? Kind::Initialized
                                                     : Kind::Unknown,
              {}};
    if (a.range && b.range)
      return {a.kind,
              {{std::min(a.range->first, b.range->first),
                std::max(a.range->second, b.range->second)}}};
    return {a.kind, {}};
  }

  void print(raw_ostream &os) const {
    os << static_cast<unsigned>(kind);
    if (range)
      os << " [" << range->first << ", " << range->second << ']';
  }
};

class SlotLattice : public dataflow::Lattice<ValueFacts> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SlotLattice)
  using Lattice::Lattice;
};

class SlotFacts : public dataflow::SparseForwardDataFlowAnalysis<SlotLattice> {
  using Kind = ValueFacts::Kind;

public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SlotFacts)
  using SparseForwardDataFlowAnalysis::SparseForwardDataFlowAnalysis;

  void setToEntryState(SlotLattice *lattice) override {
    propagateIfChanged(lattice, lattice->join(ValueFacts{Kind::Unknown, {}}));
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
  static ValueFacts transfer(Operation *op,
                             ArrayRef<const SlotLattice *> operands) {
    if (auto number = dyn_cast<dyn::NumberOp>(op)) {
      double value = number.getValueAttr().getValueAsDouble();
      if (value >= INT32_MIN && value <= INT32_MAX &&
          std::trunc(value) == value && !(value == 0 && std::signbit(value))) {
        auto integer = static_cast<int32_t>(value);
        return {Kind::Number, {{integer, integer}}};
      }
      return {Kind::Number, {}};
    }
    if (isa<dyn::HoleOp>(op))
      return {Kind::Hole, {}};
    if (isa<dyn::UndefinedOp>(op))
      return {Kind::Undefined, {}};
    if (isa<dyn::NullOp>(op))
      return {Kind::Null, {}};
    if (isa<dyn::BoolOp>(op))
      return {Kind::Boolean, {}};
    if (isa<dyn::StringOp>(op))
      return {Kind::String, {}};
    if (isa<dyn::TypeHintOp>(op))
      return operands.front()->getValue();
    if (isa<dyn::CheckInitOp>(op)) {
      ValueFacts input = operands.front()->getValue();
      return input.kind == Kind::Bottom || input.isInitialized()
                 ? input
                 : ValueFacts{Kind::Unknown, {}};
    }

    if (isa<dyn::NumberSubOp>(op))
      return {Kind::Number, {}};

    // Number operations cannot throw or return a non-Number on these inputs.
    // Keep ranges on literals and CFG merges only so loop induction never
    // grows a range one iteration at a time.
    if (auto binary = dyn_cast<dyn::BinaryOp>(op);
        binary && (binary.getKind() == dyn::BinaryKind::Sub ||
                   binary.getKind() == dyn::BinaryKind::Add)) {
      const auto &left = operands[0]->getValue();
      const auto &right = operands[1]->getValue();
      if (left.kind == Kind::Bottom || right.kind == Kind::Bottom)
        return {};
      if (left.kind == Kind::Number && right.kind == Kind::Number)
        return {Kind::Number, {}};
    }
    if (auto unary = dyn_cast<dyn::UnaryOp>(op);
        unary && (unary.getKind() == dyn::UnaryKind::Inc ||
                  unary.getKind() == dyn::UnaryKind::Dec)) {
      Kind input = operands.front()->getValue().kind;
      if (input == Kind::Bottom || input == Kind::Number)
        return {input, {}};
    }
    return {Kind::Unknown, {}};
  }
};

struct SubtractionFacts {
  unsigned numericOperands = 0;
  bool bounded = false;
};

// Take the snapshot before dialect conversion starts rewriting the SSA graph.
struct LoweringFacts {
  LogicalResult analyze(ModuleOp module) {
    SmallVector<Operation *> checks;
    SmallVector<Operation *> numericSites;
    module.walk([&](Operation *op) {
      if (isa<dyn::CheckInitOp, dyn::IsExceptionOp>(op))
        checks.push_back(op);
      if (isa<dyn::NumberPairOp, dyn::NumberSubOp>(op))
        numericSites.push_back(op);
      if (auto binary = dyn_cast<dyn::BinaryOp>(op);
          binary && binary.getKind() == dyn::BinaryKind::Sub)
        numericSites.push_back(op);
    });
    if (checks.empty() && numericSites.empty())
      return success();

    DataFlowSolver solver(DataFlowConfig().setInterprocedural(false));
    solver.load<dataflow::DeadCodeAnalysis>();
    solver.load<dataflow::SparseConstantPropagation>();
    solver.load<SlotFacts>();
    if (failed(solver.initializeAndRun(module)))
      return failure();

    auto lookup = [&](Value value) {
      const auto *state = solver.lookupState<SlotLattice>(value);
      return state ? state->getValue() : ValueFacts{};
    };
    for (Operation *check : checks) {
      if (lookup(check->getOperand(0)).isInitialized())
        initialized.insert(check);
    }
    for (Operation *op : numericSites) {
      ValueFacts lhs = lookup(op->getOperand(0));
      ValueFacts rhs = lookup(op->getOperand(1));
      SubtractionFacts proof;
      if (lhs.kind == ValueFacts::Kind::Number)
        proof.numericOperands |= 1;
      if (rhs.kind == ValueFacts::Kind::Number)
        proof.numericOperands |= 2;
      // The difference of two int32 values is always a finite Number.
      proof.bounded = lhs.range && rhs.range;
      if (proof.numericOperands)
        subtraction.try_emplace(op, proof);
    }
    return success();
  }

  llvm::DenseSet<Operation *> initialized;
  llvm::DenseMap<Operation *, SubtractionFacts> subtraction;
};
