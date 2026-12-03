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
    uint32_t column = op.getUtf16Column().value_or(source.getColumn());
    // At most 32 bytes of punctuation and decimal coordinates are added.
    if (file.empty() || file.contains('\0') || column == 0 ||
        name.size() + file.size() > UINT32_MAX - 32)
      return op.emitOpError("invalid stack frame coordinates or display text");

    // Each used record has a private address that identifies the logical PC.
    // Interning gives equal frames the same address and allows LLVM to drop
    // individual rows when their uses disappear.
    std::string row(TSLLVM_STACK_NAME, '\0');
    auto *fields = reinterpret_cast<uint8_t *>(row.data());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_NAME_LENGTH, name.size());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_LINE, source.getLine());
    tsllvm_source_write_u32(fields + TSLLVM_STACK_COLUMN, column);
    row.append(name.data(), name.size());
    row.append(file.data(), file.size());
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
    Value frame;
    {
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(&function.getFunctionBody().front());
      // Reserve the two pointer fields of tsstack_frame once per activation.
      frame = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.ptr(),
                                     rt.constI64(rw, loc, 2), 0);
    }
    rt.call(rw, loc, "tsllvm_rt_stack_enter", {frame, adaptor.getSite()});
    rw.replaceOp(op, frame);
    return success();
  }
};

} // namespace

void populateStackPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<StackSiteLowering, StackEnterLowering,
               RuntimeCallLowering<dyn::StackFormatFrameOp>,
               RuntimeCallLowering<dyn::StackLeaveOp>,
               RuntimeCallLowering<dyn::StackActiveSiteOp>,
               RuntimeCallLowering<dyn::StackCaptureOp>>(
      converter, patterns.getContext(), rt);
}
