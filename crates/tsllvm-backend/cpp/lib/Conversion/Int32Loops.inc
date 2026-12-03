// Version a bounded straight-line loop when its entering values are exact
// int32s. The checked version cannot observe a partial iteration. Its exits
// pass the pre-iteration state to the original compiled Number loop.
class Int32Loops {
  struct Edge {
    Operation *branch = nullptr;
    unsigned index = 0;

    ValueRange arguments() const {
      auto operands =
          cast<BranchOpInterface>(branch).getSuccessorOperands(index);
      return operands.getForwardedOperands();
    }
  };

  struct Loop {
    Edge entry, backedge;
    Block *header = nullptr;
    Value test;
    bool testWhenTrue = false;
    SmallVector<Operation *> beforeTest, afterTest;
  };

public:
  Int32Loops(const LoweringFacts &facts, bool multiply)
      : facts(facts), multiply(multiply) {}

  void rewrite(ModuleOp module) {
    module.walk([&](func::FuncOp fn) {
      SmallVector<Loop> plans;
      DominanceInfo dominance(fn);
      for (Block &block : fn.getBody())
        if (auto loop = plan(&block, dominance))
          plans.push_back(std::move(*loop));
      for (const Loop &loop : plans)
        emit(loop);
    });
  }

private:
  std::optional<int32_t> constant(Value value) const {
    if (auto op = value.getDefiningOp<arith::ConstantOp>())
      if (auto attr = dyn_cast<FloatAttr>(op.getValue()))
        return exactInt32(attr.getValueAsDouble());
    return std::nullopt;
  }

  bool hasRange(Value value) const {
    return value.getType().isF64() &&
           (constant(value) || facts.get(value).range.has_value());
  }

  static std::optional<arith::CmpIPredicate>
  comparison(arith::CmpFPredicate pred) {
    using FP = arith::CmpFPredicate;
    using Int = arith::CmpIPredicate;
    switch (pred) {
    case FP::OEQ:
      return Int::eq;
    case FP::UNE:
    case FP::ONE:
      return Int::ne;
    case FP::OLT:
      return Int::slt;
    case FP::OLE:
      return Int::sle;
    case FP::OGT:
      return Int::sgt;
    case FP::OGE:
      return Int::sge;
    default:
      return std::nullopt;
    }
  }

  static std::optional<unsigned> fixedSuccessor(Operation *branch) {
    if (isa<cf::BranchOp>(branch))
      return 0;
    if (auto cond = dyn_cast<cf::CondBranchOp>(branch))
      if (auto test = cond.getCondition().getDefiningOp<arith::ConstantOp>())
        if (auto value = dyn_cast<IntegerAttr>(test.getValue()))
          return value.getInt() ? 0 : 1;
    return std::nullopt;
  }

  std::optional<Loop> plan(Block *header, DominanceInfo &dominance) const {
    Loop loop;
    loop.header = header;
    if (header->isEntryBlock() || !header->getNumArguments())
      return std::nullopt;
    for (BlockOperand &edge : header->getUses()) {
      Operation *branch = edge.getOwner();
      auto successor = fixedSuccessor(branch);
      if (!successor || *successor != edge.getOperandNumber())
        return std::nullopt;
      auto &slot = dominance.dominates(header, branch->getBlock())
                       ? loop.backedge
                       : loop.entry;
      if (slot.branch)
        return std::nullopt;
      slot = {branch, *successor};
    }
    if (!loop.entry.branch || !loop.backedge.branch ||
        !llvm::all_of(loop.entry.arguments(),
                      [&](Value value) { return hasRange(value); }))
      return std::nullopt;

    llvm::DenseSet<Value> exact(header->args_begin(), header->args_end());
    auto canUse = [&](Value value) {
      return value.getType().isF64() &&
             (exact.contains(value) || constant(value) ||
              (hasRange(value) &&
               dominance.dominates(value, loop.entry.branch)));
    };
    // Bound the size of the version and require a single uninterrupted path
    // from the test to the latch. Elided exception branches are constant.
    Block *block = header;
    unsigned blocks = 0, cost = 0, updates = 0;
    do {
      if (++blocks > 48 ||
          (block != header &&
           (block->getNumArguments() || !block->getSinglePredecessor())))
        return std::nullopt;

      auto &ops = loop.test ? loop.afterTest : loop.beforeTest;
      for (Operation &op : block->without_terminator()) {
        if (isa<arith::ConstantOp>(op))
          continue;
        if (++cost > 12)
          return std::nullopt;
        if (auto cmp = dyn_cast<arith::CmpFOp>(op)) {
          if (!comparison(cmp.getPredicate()) || !canUse(cmp.getLhs()) ||
              !canUse(cmp.getRhs()))
            return std::nullopt;
        } else if (isa<arith::AddFOp, arith::SubFOp>(op) ||
                   (multiply && isa<arith::MulFOp>(op))) {
          if (!canUse(op.getOperand(0)) || !canUse(op.getOperand(1)))
            return std::nullopt;
          exact.insert(op.getResult(0));
          ++updates;
        } else {
          return std::nullopt;
        }
        ops.push_back(&op);
      }
      Operation *term = block->getTerminator();
      if (auto successor = fixedSuccessor(term)) {
        block = term->getSuccessor(*successor);
      } else if (auto br = dyn_cast<cf::CondBranchOp>(term)) {
        if (loop.test || ops.empty() || !isa<arith::CmpFOp>(ops.back()) ||
            ops.back()->getResult(0) != br.getCondition())
          return std::nullopt;
        bool onTrue = dominance.dominates(br.getTrueDest(),
                                          loop.backedge.branch->getBlock());
        bool onFalse = dominance.dominates(br.getFalseDest(),
                                           loop.backedge.branch->getBlock());
        if (onTrue == onFalse)
          return std::nullopt;
        loop.test = br.getCondition();
        loop.testWhenTrue = onTrue;
        block = onTrue ? br.getTrueDest() : br.getFalseDest();
      } else {
        return std::nullopt;
      }
    } while (block != header);

    if (!loop.test || !updates ||
        !llvm::all_of(loop.backedge.arguments(), canUse))
      return std::nullopt;
    return loop;
  }

  void emit(Loop loop) const {
    OpBuilder builder(loop.entry.branch);
    Location loc = loop.entry.branch->getLoc();
    Type i32 = builder.getI32Type();
    Type pair = LLVM::LLVMStructType::getLiteral(builder.getContext(),
                                                 {i32, builder.getI1Type()});
    auto *fast = new Block();
    auto *update = new Block();
    auto *resume = new Block();
    Region *region = loop.header->getParent();
    for (Block *block : {fast, update, resume})
      region->getBlocks().insert(loop.header->getIterator(), block);

    llvm::DenseMap<Value, Value> mapped;
    auto getInt = [&](Value value) -> Value {
      if (Value native = mapped.lookup(value))
        return native;
      if (auto entry = constant(value))
        return arith::ConstantIntOp::create(builder, loc, *entry, 32);
      return arith::FPToSIOp::create(builder, loc, i32, value);
    };

    SmallVector<Value> initial;
    for (auto [argument, value] :
         llvm::zip_equal(loop.header->getArguments(), loop.entry.arguments())) {
      initial.push_back(getInt(value));
      mapped.insert({argument, fast->addArgument(i32, argument.getLoc())});
    }
    cf::BranchOp::create(builder, loc, fast, initial);
    loop.entry.branch->erase();

    builder.setInsertionPointToStart(fast);
    Value overflow;
    auto translate = [&](ArrayRef<Operation *> ops) {
      for (Operation *op : ops) {
        Location site = op->getLoc();
        Value lhs = getInt(op->getOperand(0)), rhs = getInt(op->getOperand(1));
        if (auto cmp = dyn_cast<arith::CmpFOp>(op)) {
          mapped[op->getResult(0)] = arith::CmpIOp::create(
              builder, site, *comparison(cmp.getPredicate()), lhs, rhs);
          continue;
        }
        Value checked;
        bool isMultiply = isa<arith::MulFOp>(op);
        if (isMultiply)
          checked =
              LLVM::SMulWithOverflowOp::create(builder, site, pair, lhs, rhs);
        else if (isa<arith::AddFOp>(op))
          checked =
              LLVM::SAddWithOverflowOp::create(builder, site, pair, lhs, rhs);
        else
          checked =
              LLVM::SSubWithOverflowOp::create(builder, site, pair, lhs, rhs);
        Value result = LLVM::ExtractValueOp::create(builder, site, checked,
                                                    ArrayRef<int64_t>{0});
        mapped[op->getResult(0)] = result;
        Value failed = LLVM::ExtractValueOp::create(builder, site, checked,
                                                    ArrayRef<int64_t>{1});
        if (isMultiply) {
          // A zero product with opposite signs is -0 in JS. Resume the
          // original Number loop from before this iteration to preserve it.
          Value zero = arith::ConstantIntOp::create(builder, site, 0, 32);
          Value zeroProduct = arith::CmpIOp::create(
              builder, site, arith::CmpIPredicate::eq, result, zero);
          Value signs = arith::XOrIOp::create(builder, site, lhs, rhs);
          Value oppositeSigns = arith::CmpIOp::create(
              builder, site, arith::CmpIPredicate::slt, signs, zero);
          Value negativeZero =
              arith::AndIOp::create(builder, site, zeroProduct, oppositeSigns);
          failed = arith::OrIOp::create(builder, site, failed, negativeZero);
        }
        if (overflow)
          failed = arith::OrIOp::create(builder, site, overflow, failed);
        overflow = failed;
      }
    };

    translate(loop.beforeTest);
    Value test = mapped.lookup(loop.test);
    cf::CondBranchOp::create(builder, loc, test,
                             loop.testWhenTrue ? update : resume, ValueRange{},
                             loop.testWhenTrue ? resume : update, ValueRange{});

    builder.setInsertionPointToStart(update);
    translate(loop.afterTest);
    SmallVector<Value> next;
    for (Value value : loop.backedge.arguments())
      next.push_back(getInt(value));
    cf::CondBranchOp::create(builder, loc, overflow, resume, ValueRange{}, fast,
                             next);

    builder.setInsertionPointToStart(resume);
    SmallVector<Value> state;
    for (BlockArgument arg : fast->getArguments())
      state.push_back(
          arith::SIToFPOp::create(builder, loc, builder.getF64Type(), arg));
    cf::BranchOp::create(builder, loc, loop.header, state);
  }

  const LoweringFacts &facts;
  bool multiply;
};
