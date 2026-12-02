// Capture copying and native call specialization preserve branch behavior and
// CFG structure. Save the executable block and edge proofs independently from
// the SSA value lattices, which need to be solved again after each rewrite.
class SlotControlFlow {
  using Edge = dataflow::CFGEdge;
  using Executable = dataflow::Executable;

public:
  static std::optional<SlotControlFlow> record(ModuleOp module,
                                               DataFlowSolver &solver) {
    SlotControlFlow flow;
    auto walked = module.walk([&](Operation *op) {
      // Region control flow also carries predecessor and input mappings.
      if (isa<RegionBranchOpInterface>(op))
        return WalkResult::interrupt();
      for (Region &region : op->getRegions())
        for (Block &block : region) {
          if (!isLive(solver, solver.getProgramPointBefore(&block)))
            continue;
          flow.blocks.push_back(&block);
          if (block.empty())
            continue;
          for (Block *successor : block.back().getSuccessors())
            if (isLive(solver,
                       solver.getLatticeAnchor<Edge>(&block, successor)))
              flow.edges.emplace_back(&block, successor);
        }
      return WalkResult::advance();
    });
    if (walked.wasInterrupted())
      return std::nullopt;
    return flow;
  }

  void restore(DataFlowSolver &solver) const {
    for (Block *block : blocks)
      (void)solver
          .getOrCreateState<Executable>(solver.getProgramPointBefore(block))
          ->setToLive();
    for (auto [from, to] : edges)
      (void)solver
          .getOrCreateState<Executable>(solver.getLatticeAnchor<Edge>(from, to))
          ->setToLive();
  }

private:
  template <typename Anchor>
  static bool isLive(DataFlowSolver &solver, Anchor anchor) {
    const auto *state = solver.lookupState<Executable>(anchor);
    return state && state->isLive();
  }

  SmallVector<Block *> blocks;
  SmallVector<std::pair<Block *, Block *>> edges;
};
