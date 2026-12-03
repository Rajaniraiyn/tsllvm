// Included by LlvmPipeline.cpp. Classify lowered globals by the storage
// contract of their defining operation. A property IC's integer cache has no
// edge.
static constexpr llvm::StringLiteral ProgramHeapRoots = "tsjs_heap_roots";
static constexpr llvm::StringLiteral MacProgramHeapRootBinding =
    "tsllvm_rt_program_heap_roots";

static bool emitProgramHeapRoots(llvm::Module &program) {
  const auto &triple = program.getTargetTriple();
  const bool arm64 = triple.getArch() == llvm::Triple::aarch64;
  const bool linuxTarget =
      triple.isOSLinux() && (arm64 || triple.getArch() == llvm::Triple::x86_64);
  const bool macTarget = triple.isMacOSX() && arm64;
  if ((!linuxTarget && !macTarget) ||
      !(program.getFunction("tsllvm_rt_async_drain") ||
        program.getFunction("tsllvm_rt_heap_poll")))
    return false;

  llvm::SmallVector<llvm::Constant *> boxed, raw;
  for (auto &slot : program.globals()) {
    if (slot.use_empty() || !slot.getValueType()->isIntegerTy(64))
      continue;
    auto name = slot.getName();
    if (name.starts_with(TSLLVM_GLOBAL_SLOT_PREFIX) ||
        name.starts_with(TSLLVM_BOXED_CACHE_PREFIX))
      boxed.push_back(&slot);
    else if (name.starts_with(TSLLVM_RAW_CACHE_PREFIX))
      raw.push_back(&slot);
  }
  auto boxedCount = boxed.size();
  boxed.append(raw.begin(), raw.end());
  auto &context = program.getContext();
  auto *ptr = llvm::PointerType::getUnqual(context);
  auto *array = llvm::ArrayType::get(ptr, boxed.size());
  auto *table = new llvm::GlobalVariable(
      program, array, true, llvm::GlobalValue::PrivateLinkage,
      llvm::ConstantArray::get(array, boxed), "tsjs.heap.slots");
  auto *type = llvm::FunctionType::get(ptr, {ptr, ptr}, false);
  auto *roots = llvm::Function::Create(type, llvm::GlobalValue::ExternalLinkage,
                                       ProgramHeapRoots, program);
  roots->setVisibility(llvm::GlobalValue::HiddenVisibility);
  llvm::IRBuilder<> entry(llvm::BasicBlock::Create(context, "entry", roots));
  entry.CreateStore(entry.getInt64(boxedCount), roots->getArg(0));
  entry.CreateStore(entry.getInt64(boxed.size()), roots->getArg(1));
  entry.CreateRet(table);
  return true;
}
