#include "RuntimeImport.h"

#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/Attributes.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/Linker/IRMover.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/raw_ostream.h"

namespace {

// The object is compiled from the matching runtime bitcode. Preserve the
// verified call contracts even when its private dependencies prevent inlining.
void copyRuntimeContracts(llvm::Function &declaration,
                          const llvm::Function &definition) {
  using A = llvm::Attribute;
  const auto attributes = definition.getAttributes();
  for (auto kind :
       {A::Memory, A::NoUnwind, A::NoFree, A::NoSync, A::WillReturn})
    if (A attr = attributes.getFnAttr(kind); attr.isValid())
      declaration.addFnAttr(attr);
  for (auto kind : {A::NoAlias, A::NonNull, A::Range, A::NoUndef})
    if (A attr = attributes.getRetAttr(kind); attr.isValid())
      declaration.addRetAttr(attr);
}

// Import only bounded bodies whose references the native runtime can resolve.
// The object supplies the canonical definitions, including all private state.
bool canImport(const llvm::Function &function) {
  if (!function.hasExternalLinkage() || function.hasComdat() ||
      function.hasPersonalityFn() || function.hasPrefixData() ||
      function.hasPrologueData() ||
      function.hasFnAttribute(llvm::Attribute::NoInline) ||
      function.getInstructionCount() > 100)
    return false;

  llvm::SmallPtrSet<const llvm::Value *, 32> seen;
  llvm::SmallVector<const llvm::Value *> pending;
  for (const llvm::Instruction &inst : llvm::instructions(function)) {
    if (const auto *call = llvm::dyn_cast<llvm::CallBase>(&inst);
        call && (call->isInlineAsm() ||
                 call->getMetadata(llvm::LLVMContext::MD_callees)))
      return false;
    for (const llvm::Use &use : inst.operands())
      if (llvm::isa<llvm::Constant>(use.get()))
        pending.push_back(use.get());
  }
  while (!pending.empty()) {
    const auto *operand = pending.pop_back_val();
    if (!seen.insert(operand).second)
      continue;
    if (const auto *global = llvm::dyn_cast<llvm::GlobalValue>(operand)) {
      if (global->hasLocalLinkage())
        return false;
      continue;
    }
    if (llvm::isa<llvm::BlockAddress>(operand))
      return false;
    for (const llvm::Use &use : llvm::cast<llvm::Constant>(operand)->operands())
      pending.push_back(use.get());
  }
  return true;
}

} // namespace

llvm::Expected<unsigned>
tsllvm::importRuntime(llvm::Module &program,
                      std::unique_ptr<llvm::Module> runtime) {
  llvm::SmallVector<llvm::GlobalValue *> imports;
  for (llvm::Function &declaration : program) {
    if (!declaration.isDeclaration() || declaration.use_empty())
      continue;
    auto *definition = runtime->getFunction(declaration.getName());
    if (!definition)
      continue;
    if (definition->getFunctionType() != declaration.getFunctionType() ||
        definition->getCallingConv() != declaration.getCallingConv()) {
      std::string declared, defined;
      llvm::raw_string_ostream(declared) << *declaration.getFunctionType();
      llvm::raw_string_ostream(defined) << *definition->getFunctionType();
      return llvm::createStringError(
          "runtime ABI mismatch for " + declaration.getName().str() +
          ": compiler declares " + declared + ", runtime defines " + defined);
    }
    if (!definition->isMaterializable())
      continue;
    if (auto error = definition->materialize())
      return error;
    if (definition->hasExternalLinkage())
      copyRuntimeContracts(declaration, *definition);
    if (!canImport(*definition))
      continue;
    definition->setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
    definition->setDSOLocal(true);
    imports.push_back(definition);
  }
  if (imports.empty())
    return 0;
  if (auto error =
          llvm::IRMover(program).move(std::move(runtime), imports, nullptr,
                                      /*IsPerformingImport=*/true))
    return std::move(error);
  return imports.size();
}
