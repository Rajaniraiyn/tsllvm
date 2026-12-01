// Prepare the LLVM dialect's debug scopes. Its exporter translates the
// existing operation locations along with these scopes to LLVM debug info.
void addDebugScopes(mlir::PassManager &pm, mlir::ModuleOp module,
                    const TsllvmCompileOptionsV1 &opts) {
  auto *context = module.getContext();
  // The parser assigns its input-buffer location to IR with no explicit
  // source location. Such synthetic instructions do not have a JS line.
  module.walk([&](mlir::Operation *op) {
    auto loc = llvm::dyn_cast<mlir::FileLineColLoc>(op->getLoc());
    if (!loc || loc.getFilename().getValue() != "program.mlir")
      return;
    // Preparing the debug scopes also enables the LLVM dialect verifier's
    // call-site location requirement. Keep synthetic calls at line zero.
    if (llvm::isa<mlir::func::CallOp, mlir::LLVM::CallOp>(op))
      op->setLoc(
          mlir::FileLineColLoc::get(context, "<compiler-generated>", 0, 0));
    else
      op->setLoc(mlir::UnknownLoc::get(context));
  });

  mlir::LLVM::DIScopeForLLVMFuncOpPassOptions passOptions;
  passOptions.emissionKind = opts.flags & TsllvmDebugFull
                                 ? mlir::LLVM::DIEmissionKind::Full
                                 : mlir::LLVM::DIEmissionKind::LineTablesOnly;
  auto *entry = module.lookupSymbol("mod0.eval");
  if (!entry)
    entry = module.lookupSymbol("tsjs_main");
  if (entry) {
    if (auto loc = entry->getLoc()->findInstanceOf<mlir::FileLineColLoc>()) {
      auto path = loc.getFilename().getValue();
      auto file =
          mlir::LLVM::DIFileAttr::get(context, llvm::sys::path::filename(path),
                                      llvm::sys::path::parent_path(path));
      auto unit = mlir::LLVM::DICompileUnitAttr::get(
          mlir::DistinctAttr::create(mlir::UnitAttr::get(context)),
          llvm::dwarf::DW_LANG_C, file,
          mlir::StringAttr::get(context, "tsllvm"), opts.optLevel != 0,
          passOptions.emissionKind);
      module->setLoc(mlir::FusedLoc::get(context, {loc}, unit));
    }
  }
  pm.addPass(mlir::LLVM::createDIScopeForLLVMFuncOpPass(passOptions));
}

// Internal calls with debug scopes on both ends must have a location for
// inlining. A zero line leaves synthetic calls unmapped in the line table.
void locateSyntheticCalls(mlir::ModuleOp module) {
  module.walk([](mlir::LLVM::CallOp call) {
    if (call.getLoc()->findInstanceOf<mlir::FileLineColLoc>())
      return;
    auto parent = call->getParentOfType<mlir::LLVM::LLVMFuncOp>();
    if (!parent)
      return;
    auto loc = parent.getLoc()->findInstanceOf<mlir::FileLineColLoc>();
    auto file = loc ? loc.getFilename().getValue() : "<compiler-generated>";
    call->setLoc(mlir::FileLineColLoc::get(call.getContext(), file, 0, 0));
  });
}

// When LTO inlines the JS entry into the C main, DWARF needs an enclosing
// scope for its inline records. Keep the C entry and its call on line zero.
void anchorRuntimeEntryDebugInfo(llvm::Module &module) {
  auto *main = module.getFunction("main");
  auto *entry = module.getFunction("tsjs_main");
  auto *entryScope = entry ? entry->getSubprogram() : nullptr;
  if (!main || main->isDeclaration() || main->getSubprogram() || !entryScope)
    return;
  auto *unit = entryScope->getUnit();
  if (!unit)
    return;

  llvm::DIBuilder builder(module, /*AllowUnresolved=*/true, unit);
  auto *file = builder.createFile("<compiler-generated>", "");
  auto *type = builder.createSubroutineType(builder.getOrCreateTypeArray({}));
  auto flags = llvm::DISubprogram::SPFlagDefinition;
  if (unit->isOptimized())
    flags |= llvm::DISubprogram::SPFlagOptimized;
  auto *scope =
      builder.createFunction(file, main->getName(), main->getName(), file, 0,
                             type, 0, llvm::DINode::FlagArtificial, flags);
  main->setSubprogram(scope);
  for (auto *user : entry->users()) {
    auto *call = llvm::dyn_cast<llvm::CallBase>(user);
    if (call && call->getFunction() == main &&
        call->getCalledFunction() == entry)
      call->setDebugLoc(
          llvm::DILocation::get(module.getContext(), 0, 0, scope));
  }
  builder.finalize();
}
