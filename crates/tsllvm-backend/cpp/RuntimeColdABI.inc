// The poll is the only generated call into this cold runtime ABI. Read the
// convention from the same C bitcode used to build the native runtime object.
static std::string bindHeapPollABI(const llvm::Module &runtime,
                                   llvm::Module &program) {
  auto *poll = program.getFunction("tsllvm_rt_heap_poll");
  if (!poll)
    return {};
  const auto *definition = runtime.getFunction(poll->getName());
  if (!definition ||
      (definition->isDeclaration() && !definition->isMaterializable()) ||
      !poll->isDeclaration() ||
      definition->getFunctionType() != poll->getFunctionType())
    return "incompatible runtime heap poll ABI";
  auto convention = definition->getCallingConv();
  if (convention != llvm::CallingConv::C &&
      convention != llvm::CallingConv::PreserveMost)
    return "unsupported runtime heap poll calling convention";
  for (llvm::User *user : poll->users()) {
    auto *call = llvm::dyn_cast<llvm::CallInst>(user);
    if (!call || call->getCalledFunction() != poll ||
        call->getFunctionType() != poll->getFunctionType())
      return "expected a direct runtime heap poll call";
    call->setCallingConv(convention);
  }
  poll->setCallingConv(convention);
  return {};
}
