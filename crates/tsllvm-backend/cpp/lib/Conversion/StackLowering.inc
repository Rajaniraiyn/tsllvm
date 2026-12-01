struct StackSiteLowering : RtPattern<dyn::StackSiteOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackSiteOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto origin = dyn_cast<LocationAttr>(op.getSource());
    auto source =
        origin ? origin.findInstanceOf<FileLineColLoc>() : FileLineColLoc{};
    if (!source || source.getLine() == 0 || source.getColumn() == 0)
      return op.emitOpError("requires a source line and column");

    auto name = op.getDisplayName();
    auto file = source.getFilename().getValue();
    uint32_t column = op.getUtf16Column().value_or(source.getColumn());
    // Leave room for the header, prefixes, punctuation and coordinates.
    if (file.empty() || file.contains('\0') || column == 0 ||
        name.size() + file.size() > UINT32_MAX - 64)
      return op.emitOpError("invalid stack frame coordinates or display text");

    // Each used record has a private address that identifies the logical PC.
    // Interning gives equal frames the same address and allows LLVM to drop
    // individual rows when their uses disappear.
    std::string row;
    uint32_t flags = 0;
    if (op.getAsyncFrame())
      flags |= TSLLVM_STACK_ASYNC;
    if (op.getConstructorFrame())
      flags |= TSLLVM_STACK_CONSTRUCTOR;
    for (uint32_t field :
         {static_cast<uint32_t>(name.size()), source.getLine(), column, flags})
      for (unsigned shift = 0; shift != 32; shift += 8)
        row.push_back(static_cast<char>(field >> shift));
    row.append(name.data(), name.size());
    row.append(file.data(), file.size());
    rw.replaceOp(op, rt.bytesPtr(rw, source, row));
    return success();
  }
};

struct StackFormatFrameLowering : RtPattern<dyn::StackFormatFrameOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackFormatFrameOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    StringRef formatter = op.getBare() ? "tsllvm_rt_stack_format_call_site"
                                       : "tsllvm_rt_stack_format_frame";
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), formatter, rt.i64(), {adaptor.getSite()}));
    return success();
  }
};

struct StackEnterLowering : RtPattern<dyn::StackEnterOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackEnterOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto parent = op->getParentOfType<FunctionOpInterface>();
    if (!parent)
      return op.emitOpError("requires a native activation");
    auto loc = op.getLoc();
    Value frame;
    {
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(&parent.getFunctionBody().front());
      // A site can execute repeatedly in a loop. Reserve tsstack_frame
      // once per native activation, with its native pointer alignment.
      auto frameType = LLVM::LLVMStructType::getLiteral(
          rw.getContext(), {rt.ptr(), rt.ptr(), rt.i64()});
      auto size = rt.constI64(rw, loc, 1);
      frame = LLVM::AllocaOp::create(rw, loc, rt.ptr(), frameType, size, 0);
    }
    Value identity = adaptor.getIdentity();
    if (!identity)
      identity = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    rt.call(rw, loc, "tsllvm_rt_stack_enter", rt.voidTy(),
            {frame, adaptor.getSite(), identity});
    rw.replaceOp(op, frame);
    return success();
  }
};

struct StackLeaveLowering : RtPattern<dyn::StackLeaveOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackLeaveOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_stack_leave", rt.voidTy(),
            {adaptor.getFrame()});
    rw.eraseOp(op);
    return success();
  }
};

struct StackCaptureLowering : RtPattern<dyn::StackCaptureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackCaptureOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto loc = op.getLoc();
    Value skip = adaptor.getSkip();
    if (!skip)
      skip = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_stack_capture", rt.i64(),
                             {adaptor.getTarget(), skip}));
    return success();
  }
};
