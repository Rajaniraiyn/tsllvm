static ts_console_method consoleMethod(dyn::ConsoleMethodAttr method) {
  using dyn::ConsoleMethod;
  switch (method ? method.getValue() : ConsoleMethod::Log) {
  case ConsoleMethod::Log:
    return TS_CONSOLE_LOG;
  case ConsoleMethod::Error:
    return TS_CONSOLE_ERROR;
  case ConsoleMethod::Assert:
    return TS_CONSOLE_ASSERT;
  case ConsoleMethod::Group:
    return TS_CONSOLE_GROUP;
  case ConsoleMethod::GroupEnd:
    return TS_CONSOLE_GROUP_END;
  case ConsoleMethod::Count:
    return TS_CONSOLE_COUNT;
  case ConsoleMethod::CountReset:
    return TS_CONSOLE_COUNT_RESET;
  }
  llvm_unreachable("invalid console method");
}

static int consoleStream(ts_console_method method) {
  return method == TS_CONSOLE_ERROR || method == TS_CONSOLE_ASSERT ? 2 : 1;
}

// Run before dialect conversion materializes boxed constants. Standard
// canonicalization has already propagated and folded primitive expressions.
static void prepareConsoleCalls(Runtime &rt, bool fold) {
  SmallVector<dyn::PrintOp> prints;
  // Observed native methods can change console indentation through any call.
  rt.module.walk([&](Operation *op) {
    rt.groupedConsole |=
        isa<dyn::RealmGlobalOp, dyn::RealmGetOp, dyn::IntrinsicValueOp,
            dyn::BuiltinGetOp, dyn::BuiltinLinkOp, dyn::IntrinsicCallOp>(op);
  });
  rt.module.walk([&](dyn::PrintOp op) {
    if (fold)
      prints.push_back(op);
    rt.groupedConsole |= consoleMethod(op.getMethodAttr()) == TS_CONSOLE_GROUP;
  });

  rt.module.walk([&](dyn::PrintArgsOp op) {
    rt.groupedConsole |= consoleMethod(op.getMethodAttr()) == TS_CONSOLE_GROUP;
  });

  for (dyn::PrintOp op : prints) {
    ts_console_method method = consoleMethod(op.getMethodAttr());
    if (method == TS_CONSOLE_GROUP_END || method == TS_CONSOLE_COUNT ||
        method == TS_CONSOLE_COUNT_RESET)
      continue;

    SmallVector<ts_constant> args;
    llvm::SmallPtrSet<Operation *, 4> producers;
    for (Value operand : op.getArgs()) {
      Attribute attr;
      if (!matchPattern(operand, m_Constant(&attr)))
        break;
      ts_constant value = dyn::primitiveConstant(attr);
      if (value.kind == TS_CONSTANT_INVALID)
        break;
      args.push_back(value);
      producers.insert(operand.getDefiningOp());
    }
    if (args.size() != op.getArgs().size())
      continue;

    size_t len;
    std::unique_ptr<char, decltype(&std::free)> bytes(
        tsllvm_console_format(method, args.data(), args.size(), &len),
        &std::free);
    OpBuilder b(op);
    Location loc = op.getLoc();
    if (bytes) {
      Value fd = rt.constI32(b, loc, consoleStream(method));
      Value data = rt.bytesPtr(b, loc, StringRef(bytes.get(), len));
      Value count = rt.constI64(b, loc, len);
      rt.call(b, loc,
              rt.groupedConsole ? "tsllvm_rt_console_write_grouped"
                                : "tsllvm_rt_console_write",
              rt.voidTy(), {fd, data, count});
    }
    if (method == TS_CONSOLE_GROUP)
      rt.call(b, loc, "tsllvm_rt_console_group", rt.voidTy(), {});
    op.erase();
    for (Operation *producer : producers)
      if (isOpTriviallyDead(producer))
        producer->erase();
  }
}

struct PrintLowering : RtPattern<dyn::PrintOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::PrintOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    ts_console_method method = consoleMethod(op.getMethodAttr());
    ValueRange args = adaptor.getArgs();
    if (method == TS_CONSOLE_GROUP_END) {
      rt.call(rw, loc, "tsllvm_rt_console_group_end", rt.voidTy(), {});
    } else {
      Value grouped = rt.constI32(rw, loc, rt.groupedConsole);
      if (method == TS_CONSOLE_COUNT || method == TS_CONSOLE_COUNT_RESET) {
        Value reset = rt.constI32(rw, loc, method == TS_CONSOLE_COUNT_RESET);
        Value label =
            args.empty() ? rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED))
                         : args.front();
        rt.call(rw, loc, "tsllvm_rt_console_count", rt.voidTy(),
                {reset, label, grouped});
      } else if ((method == TS_CONSOLE_LOG || method == TS_CONSOLE_ERROR) &&
                 args.size() == 1) {
        Value fd = rt.constI32(rw, loc, consoleStream(method));
        rt.call(rw, loc, "tsllvm_rt_console_one", rt.voidTy(),
                {fd, args.front(), grouped});
      } else {
        Value data = rt.stackArgs(rw, op, args);
        if (!data)
          return rw.notifyMatchFailure(op, "expected a function body");
        Value kind = rt.constI32(rw, loc, method);
        Value count = rt.constI64(rw, loc, args.size());
        rt.call(rw, loc, "tsllvm_rt_console", rt.voidTy(),
                {kind, data, count, grouped});
      }
    }
    rw.eraseOp(op);
    return success();
  }
};

struct PrintArgsLowering : RtPattern<dyn::PrintArgsOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::PrintArgsOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value kind = rt.constI32(rw, loc, consoleMethod(op.getMethodAttr()));
    Value grouped = rt.constI32(rw, loc, rt.groupedConsole);
    rt.call(rw, loc, "tsllvm_rt_console_apply", rt.voidTy(),
            {kind, adaptor.getArgs(), adaptor.getCount(), grouped});
    rw.eraseOp(op);
    return success();
  }
};

struct ConsoleStatusLowering : RtPattern<dyn::ConsoleStatusOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ConsoleStatusOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_console_status", rt.i64(), {}));
    return success();
  }
};
