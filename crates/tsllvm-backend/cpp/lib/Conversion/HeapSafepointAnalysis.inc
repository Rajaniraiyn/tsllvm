constexpr StringLiteral ResumableEntryAttr =
    dyn::DynDialect::ResumableEntryAttrHelper::getNameStr();

static bool isAllocatingHeapOp(Operation &op) {
  return isa<dyn::ObjectNewOp, dyn::ArrayNewOp, dyn::ClosureOp, dyn::CellOp>(
      op);
}

// Garbage also comes from runtime allocation without an allocating dyn op:
// unknown callees and string building. A direct call allocates if its
// callee does. Other operations are not polled for, so programs that never
// allocate keep no collector code.
static bool allocatesLocally(Operation &op) {
  if (isAllocatingHeapOp(op) || isa<dyn::InvokeOp, dyn::ConstructOp>(op))
    return true;
  if (auto binary = dyn_cast<dyn::BinaryOp>(op))
    return binary.getKind() == dyn::BinaryKind::Add;
  if (auto unary = dyn_cast<dyn::UnaryOp>(op))
    return unary.getKind() == dyn::UnaryKind::Tostring;
  return isa<CallOpInterface>(op) && !isa<func::CallOp>(op);
}

class AllocationSummary {
public:
  explicit AllocationSummary(ModuleOp module) : symbols(module) {
    bool changed = true;
    while (changed) {
      changed = false;
      for (auto fn : module.getOps<func::FuncOp>())
        if (!allocating.contains(fn) &&
            llvm::any_of(fn.getBody().getOps(),
                         [&](Operation &op) { return mayAllocate(op); }))
          changed = allocating.insert(fn).second;
    }
  }

  bool mayAllocate(Operation &op) const {
    if (allocatesLocally(op))
      return true;
    auto call = dyn_cast<func::CallOp>(op);
    if (!call)
      return false;
    auto callee = symbols.lookup<func::FuncOp>(call.getCallee());
    return !callee || callee.isExternal() || allocating.contains(callee);
  }

  bool mayAllocate(Block &block) const {
    return llvm::any_of(block, [&](Operation &op) { return mayAllocate(op); });
  }

private:
  SymbolTable symbols;
  llvm::DenseSet<Operation *> allocating;
};

static bool loopMayAllocate(Block &header, DominanceInfo &dominance,
                            const AllocationSummary &summary) {
  llvm::SmallPtrSet<Block *, 16> body{&header};
  SmallVector<Block *> work;
  for (Block *pred : header.getPredecessors())
    if (dominance.dominates(&header, pred))
      work.push_back(pred);
  if (work.empty())
    return false;

  while (!work.empty()) {
    Block *block = work.pop_back_val();
    if (!body.insert(block).second)
      continue;
    for (Block *pred : block->getPredecessors())
      if (dominance.dominates(&header, pred))
        work.push_back(pred);
  }
  for (Block *block : body)
    if (summary.mayAllocate(*block))
      return true;
  return false;
}

// A binding reference carried by a block argument, such as a per-iteration
// `let` cell captured by a closure, is a cell if every incoming value is.
static bool isCellReference(Value ref, llvm::SmallPtrSetImpl<Value> &seen) {
  if (isa_and_nonnull<dyn::CellOp>(ref.getDefiningOp()))
    return true;
  auto argument = dyn_cast<BlockArgument>(ref);
  if (!argument || argument.getOwner()->isEntryBlock())
    return false;
  if (!seen.insert(ref).second)
    return true;
  Block *block = argument.getOwner();
  for (auto pred = block->pred_begin(); pred != block->pred_end(); ++pred) {
    auto branch = dyn_cast<BranchOpInterface>((*pred)->getTerminator());
    if (!branch)
      return false;
    SuccessorOperands operands =
        branch.getSuccessorOperands(pred.getSuccessorIndex());
    Value incoming = operands[argument.getArgNumber()];
    if (!incoming || !isCellReference(incoming, seen))
      return false;
  }
  return true;
}

struct LiveHeapRoots {
  SmallVector<Value> boxed, localSlots, raw;

  void materializeSlots(OpBuilder &builder, Location loc) {
    for (Value slot : localSlots)
      boxed.push_back(dyn::LoadOp::create(
          builder, loc, dyn::ValueType::get(builder.getContext()), slot));
    boxed.append(raw.begin(), raw.end());
  }
};

static std::optional<LiveHeapRoots>
classifyHeapRoots(ArrayRef<Value> live,
                  const llvm::DenseMap<Value, unsigned> &valueOrder,
                  Value activeFrame = {}) {
  SmallVector<Value> sorted(live);
  llvm::sort(sorted, [&](Value lhs, Value rhs) {
    return valueOrder.lookup(lhs) < valueOrder.lookup(rhs);
  });

  LiveHeapRoots roots;
  for (Value root : sorted) {
    // The runtime publishes a certified resume frame through its owner.
    if (root == activeFrame)
      continue;
    Type type = root.getType();
    Operation *definition = root.getDefiningOp();
    if (isa<dyn::ValueType>(type)) {
      roots.boxed.push_back(root);
    } else if (isa<dyn::RefType>(type)) {
      if (isa_and_nonnull<dyn::LocalOp>(definition)) {
        // Snapshot only slots whose address cannot alias a callee's writes.
        if (!llvm::all_of(root.getUsers(), [](Operation *user) {
              return isa<dyn::LoadOp, dyn::StoreOp>(user);
            }))
          return std::nullopt;
        roots.localSlots.push_back(root);
      } else if (llvm::SmallPtrSet<Value, 4> seen;
                 isCellReference(root, seen) ||
                 (activeFrame &&
                  isa_and_nonnull<dyn::FrameRestoreOp>(definition))) {
        roots.raw.push_back(root);
      } else if (!isa_and_nonnull<dyn::GlobalRefOp>(definition)) {
        return std::nullopt;
      }
    } else if (isa<LLVM::LLVMPointerType>(type) &&
               isa_and_nonnull<dyn::StringRefLiteralOp, dyn::UnboxScalarOp>(
                   definition)) {
      roots.raw.push_back(root);
    } else if (!isa<IntegerType, FloatType>(type)) {
      return std::nullopt;
    }
  }
  return roots;
}

static bool mayInvokeGeneratorResume(Operation &op) {
  auto invoke = dyn_cast<dyn::InvokeOp>(&op);
  if (!invoke)
    return false;
  auto lookup = invoke.getCallee().getDefiningOp<dyn::ObjectGetOp>();
  if (!lookup)
    return false;
  auto name = lookup.getRight().getDefiningOp<dyn::StringOp>();
  return name && (name.getValue() == "next" || name.getValue() == "return" ||
                  name.getValue() == "throw");
}

// A safepoint in a direct callee requires a complete chain of prepared
// callers. Reject an entire callee if any incoming edge is uncovered.
static void insertHeapPolls(Runtime &rt) {
  ModuleOp module = rt.module;
  auto entry = module.lookupSymbol<func::FuncOp>("tsjs_main");
  if (!entry || entry.isExternal() || entry.getNumArguments())
    return;

  const bool hasGenerators =
      module.walk([](dyn::FrameCreateOp) { return WalkResult::interrupt(); })
          .wasInterrupted();
  auto callers = collectPrivateCallers(module, /*includeClosed=*/true);
  AllocationSummary summary(module);
  llvm::DenseMap<Operation *, Operation *> targets;
  for (const auto &[callee, calls] : callers)
    for (func::CallOp call : calls)
      targets.try_emplace(call, callee);

  struct PollSite {
    LiveHeapRoots roots;
    Value activeFrame;
  };
  llvm::MapVector<Operation *, LiveHeapRoots> callRoots;
  llvm::MapVector<Block *, PollSite> pollRoots;
  for (auto fn : module.getOps<func::FuncOp>()) {
    Value activeFrame;
    if (fn->hasAttr(ResumableEntryAttr))
      activeFrame = fn.getArgument(0);
    else if (fn != entry && !callers.count(fn))
      continue;

    Liveness liveness(fn);
    DominanceInfo dominance(fn);
    llvm::DenseMap<Value, unsigned> valueOrder;
    for (Block &block : fn.getBody()) {
      for (BlockArgument arg : block.getArguments())
        valueOrder.try_emplace(arg, valueOrder.size());
      for (Operation &op : block)
        for (Value result : op.getResults())
          valueOrder.try_emplace(result, valueOrder.size());
    }

    bool allocates = llvm::any_of(
        fn.getBody(), [&](Block &block) { return summary.mayAllocate(block); });
    for (Block &block : fn.getBody()) {
      const auto &liveOut = liveness.getLiveOut(&block);
      llvm::DenseSet<Value> live(liveOut.begin(), liveOut.end());
      for (Operation &op : llvm::reverse(block)) {
        for (Value result : op.getResults())
          live.erase(result);
        if (!activeFrame && (targets.count(&op) ||
                             (hasGenerators && mayInvokeGeneratorResume(op)))) {
          // Call results do not exist yet. Operands used only by the callee
          // become the callee's responsibility once it receives them.
          SmallVector<Value> across(live.begin(), live.end());
          if (auto roots = classifyHeapRoots(across, valueOrder))
            callRoots.try_emplace(&op, std::move(*roots));
        }
        live.insert(op.operand_begin(), op.operand_end());
      }

      bool poll = block.isEntryBlock()
                      ? fn != entry && allocates
                      : loopMayAllocate(block, dominance, summary);
      if (poll) {
        SmallVector<Value> atHeader(live.begin(), live.end());
        if (auto roots = classifyHeapRoots(atHeader, valueOrder, activeFrame))
          pollRoots.try_emplace(&block,
                                PollSite{std::move(*roots), activeFrame});
      }
    }
  }

  // Remove functions with an uncovered caller, then propagate the loss of
  // coverage down the direct call graph, including recursive components.
  llvm::DenseSet<Operation *> certified;
  llvm::DenseMap<Operation *, SmallVector<Operation *>> callees;
  SmallVector<Operation *> rejected;
  // A closed function without uses never runs, so its calls need no roots.
  auto neverRuns = [&](func::FuncOp fn) {
    return fn != entry && (fn.isPrivate() || fn->hasAttr(ClosedFunctionAttr)) &&
           SymbolTable::symbolKnownUseEmpty(fn, module);
  };
  for (const auto &[callee, calls] : callers) {
    certified.insert(callee);
    for (auto call : calls) {
      auto caller = call->getParentOfType<func::FuncOp>();
      if (neverRuns(caller))
        continue;
      if (!callRoots.count(call) || (caller != entry && !callers.count(caller)))
        rejected.push_back(callee);
      else
        callees[caller].push_back(callee);
    }
  }
  while (!rejected.empty()) {
    Operation *callee = rejected.pop_back_val();
    if (!certified.erase(callee))
      continue;
    llvm::append_range(rejected, callees.lookup(callee));
  }

  // Only publish around calls that can transitively reach an actual poll.
  llvm::DenseSet<Operation *> polling;
  SmallVector<Operation *> pending;
  for (auto &[block, site] : pollRoots) {
    Operation *fn = block->getParentOp();
    if (!site.activeFrame) {
      if (fn != entry && !certified.contains(fn))
        continue;
      if (polling.insert(fn).second)
        pending.push_back(fn);
    }
    Location loc = block->front().getLoc();
    OpBuilder builder = OpBuilder::atBlockBegin(block);
    site.roots.materializeSlots(builder, loc);
    dyn::HeapPollOp::create(builder, loc, site.activeFrame, site.roots.boxed);
  }
  for (auto &[op, roots] : callRoots) {
    if (targets.count(op))
      continue;
    Operation *fn = op->getParentOfType<func::FuncOp>();
    if (fn != entry && !certified.contains(fn))
      continue;
    // Only the runtime's matching native generator method may use the
    // certificate. A replaceable method still takes the ordinary call path.
    rt.heapGeneratorInvokes.insert(op);
    if (polling.insert(fn).second)
      pending.push_back(fn);
  }
  while (!pending.empty()) {
    Operation *callee = pending.pop_back_val();
    auto it = callers.find(callee);
    if (it == callers.end())
      continue;
    for (auto call : it->second) {
      Operation *caller = call->getParentOfType<func::FuncOp>();
      if (polling.insert(caller).second)
        pending.push_back(caller);
    }
  }

  for (auto &[op, roots] : callRoots) {
    Operation *callee = targets.lookup(op);
    if (!rt.heapGeneratorInvokes.contains(op) &&
        (!certified.contains(callee) || !polling.contains(callee)))
      continue;
    Location loc = op->getLoc();
    OpBuilder builder(op);
    roots.materializeSlots(builder, loc);
    if (roots.boxed.empty())
      continue;
    Value range = dyn::HeapRootsPushOp::create(
        builder, loc, LLVM::LLVMPointerType::get(module.getContext()),
        roots.boxed);
    builder.setInsertionPointAfter(op);
    dyn::HeapRootsPopOp::create(builder, loc, range);
  }
}
