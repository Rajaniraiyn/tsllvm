// The suspension pass supplies the same slot types to save, restore, and
// allocation. Retain their edge kinds as immutable native data for tracing.
static FailureOr<Value> frameEdges(Runtime &rt, OpBuilder &builder,
                                   Operation *op, ArrayAttr layout) {
  Location loc = op->getLoc();
  if (layout.empty()) {
    Value null = LLVM::ZeroOp::create(builder, loc, rt.ptr());
    return null;
  }
  std::string edges;
  edges.reserve(layout.size() + 1);
  for (Attribute slot : layout) {
    auto slotType = dyn_cast<TypeAttr>(slot);
    if (!slotType) {
      op->emitOpError("expected a type for each frame slot");
      return failure();
    }
    Type type = slotType.getValue();
    tsedge edge = TSLLVM_EDGE_NONE;
    if (isa<dyn::ValueType>(type))
      edge = TSLLVM_EDGE_BOXED;
    else if (isa<dyn::RefType, dyn::ArgsType, LLVM::LLVMPointerType>(type))
      edge = TSLLVM_EDGE_RAW;
    edges.push_back(static_cast<char>(edge));
  }
  edges.push_back(static_cast<char>(TSLLVM_FRAME_EDGE_END));
  return rt.bytesPtr(builder, loc, edges);
}
