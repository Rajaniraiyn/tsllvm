namespace {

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
    auto excerpt = op.getFatalExcerpt().value_or("");
    uint32_t column = op.getUtf16Column().value_or(source.getColumn());
    // Leave room for the header, prefixes, punctuation and coordinates.
    if (file.empty() || file.contains('\0') || column == 0 ||
        name.size() + file.size() + excerpt.size() > UINT32_MAX - 64)
      return op.emitOpError("invalid stack frame coordinates or display text");

    // Each used record has a private address that identifies the logical PC.
    // Interning gives equal frames the same address and allows LLVM to drop
    // individual rows when their uses disappear.
    std::string row(TSLLVM_STACK_NAME, '\0');
    auto *fields = reinterpret_cast<uint8_t *>(row.data());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_NAME_LENGTH, name.size());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_LINE,
                            op.getEvalBuiltin() ? 0 : source.getLine());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_COLUMN,
                            op.getEvalBuiltin() ? 0 : column);
    uint32_t flags = 0;
    if (op.getAsyncFrame())
      flags |= TSLLVM_STACK_ASYNC;
    if (op.getConstructorFrame())
      flags |= TSLLVM_STACK_CONSTRUCTOR;
    if (op.getCommonjsEntry())
      flags |= TSLLVM_STACK_COMMONJS_ENTRY;
    if (op.getEsmEntry())
      flags |= TSLLVM_STACK_ESM_ENTRY;
    if (op.getStrictFrame())
      flags |= TSLLVM_STACK_STRICT;
    if (op.getEvalFrame())
      flags |= TSLLVM_STACK_EVAL;
    if (op.getEvalSourceUrl())
      flags |= TSLLVM_STACK_EVAL_SOURCE_URL;
    if (op.getEvalBuiltin())
      flags |= TSLLVM_STACK_EVAL_BUILTIN;
    tsllvm_source_write_u32(fields + TSLLVM_STACK_FLAGS, flags);
    tsllvm_source_write_u32(
        fields + TSLLVM_STACK_POSITION,
        op.getUtf16Position().value_or(op.getEvalBuiltin() ? 0 : UINT32_MAX));
    tsllvm_source_write_u32(fields + TSLLVM_STACK_ENCLOSING_LINE,
                            op.getEnclosingLine().value_or(0));
    tsllvm_source_write_u32(fields + TSLLVM_STACK_ENCLOSING_COLUMN,
                            op.getEnclosingColumn().value_or(0));
    tsllvm_source_write_u32(fields + TSLLVM_STACK_EXCERPT_LENGTH,
                            excerpt.size());
    row.append(name.data(), name.size());
    if (!op.getEvalBuiltin())
      row.append(file.data(), file.size());
    if (!excerpt.empty()) {
      row.push_back('\0');
      row.append(excerpt.data(), excerpt.size());
    }
    rw.replaceOp(op, rt.bytesPtr(rw, source, row));
    return success();
  }
};

struct StackEnterLowering : RtPattern<dyn::StackEnterOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackEnterOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto function = op->getParentOfType<FunctionOpInterface>();
    if (!function)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto loc = op.getLoc();
    // The frame occupies native stack only for the duration of its call.
    // A static slot would stay reserved across every later call of the
    // activation, including a tail call that recurses.
    Value words = rt.constI64(rw, loc, TSLLVM_STACK_FRAME_WORDS);
    LLVM::StackSaveOp::create(rw, loc, rt.ptr());
    Value frame = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.i64(), words, 8);
    Value identity = adaptor.getIdentity();
    if (!identity)
      identity = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    if (Value receiver = adaptor.getReceiver())
      rt.call(rw, loc, "tsllvm_rt_stack_enter_with_receiver",
              {frame, adaptor.getSite(), identity, receiver});
    else
      rt.call(rw, loc, "tsllvm_rt_stack_enter",
              {frame, adaptor.getSite(), identity});
    rw.replaceOp(op, frame);
    return success();
  }
};

struct StackLeaveLowering : RtPattern<dyn::StackLeaveOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StackLeaveOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    // StackEnterLowering emits the stack save directly before the frame.
    auto frame = adaptor.getFrame().getDefiningOp<LLVM::AllocaOp>();
    auto saved = frame
                     ? dyn_cast_or_null<LLVM::StackSaveOp>(frame->getPrevNode())
                     : LLVM::StackSaveOp{};
    if (!saved)
      return op.emitOpError("expected a frame from dyn.stack.enter");
    auto loc = op.getLoc();
    rt.call(rw, loc, "tsllvm_rt_stack_leave", {frame});
    LLVM::StackRestoreOp::create(rw, loc, saved);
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
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_stack_capture",
                             {adaptor.getTarget(), skip}));
    return success();
  }
};

} // namespace

void populateStackPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  patterns
      .add<StackSiteLowering, StackEnterLowering, StackLeaveLowering,
           StackCaptureLowering, RuntimeCallLowering<dyn::StackFormatFrameOp>,
           RuntimeCallLowering<dyn::StackActiveSiteOp>>(
          converter, patterns.getContext(), rt);
}
