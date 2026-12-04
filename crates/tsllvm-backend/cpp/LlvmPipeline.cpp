#include "BackendPipeline.h"
#include "RuntimeImport.h"
#include "SpecializationCensus.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_layout.h"
#include "tsllvm_value.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Analysis/ConstantFolding.h"
#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/Attributes.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DIBuilder.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/DiagnosticHandler.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/MDBuilder.h"
#include "llvm/IR/Metadata.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassInstrumentation.h"
#include "llvm/IR/PassTimingInfo.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Linker/Linker.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/StandardInstrumentations.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Transforms/IPO/GlobalDCE.h"
#include "llvm/Transforms/IPO/HotColdSplitting.h"
#include "llvm/Transforms/IPO/Internalize.h"
#include "llvm/Transforms/Scalar/InstSimplifyPass.h"
#include "llvm/Transforms/Scalar/SCCP.h"
#include "llvm/Transforms/Scalar/SimplifyCFG.h"
#include "llvm/Transforms/Utils/Local.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace tsllvm::backend {
namespace {

#include "IntrinsicABI.inc"
#include "LlvmProviderDemand.inc"
#include "ProgramHeapRoots.inc"
#include "RuntimeColdABI.inc"

llvm::cl::opt<bool> slpVectorize("tsllvm-slp-vectorize", llvm::cl::init(true),
                                 llvm::cl::Hidden);
llvm::cl::opt<bool> loopVectorize("tsllvm-loop-vectorize", llvm::cl::init(true),
                                  llvm::cl::Hidden);
llvm::cl::opt<bool> loopInterleave("tsllvm-loop-interleave",
                                   llvm::cl::init(true), llvm::cl::Hidden);
llvm::cl::opt<bool> mergeFunctions("tsllvm-merge-functions",
                                   llvm::cl::init(true), llvm::cl::Hidden);
// Test only: an uncalled runtime function of about this many bytes in front
// of the runtime's ordinary text and another in front of its cold text.
llvm::cl::opt<unsigned> runtimePadding("tsllvm-runtime-padding",
                                       llvm::cl::init(0), llvm::cl::Hidden);

// Runtime and provider bitcode is tagged before the program is linked in, so
// code placement can tell the two apart after optimization.
constexpr llvm::StringLiteral RuntimeText = "tsllvm.runtime";

void markRuntimeText(llvm::Module &module) {
  auto *tag = llvm::MDNode::get(module.getContext(), {});
  for (llvm::Function &fn : module)
    if (!fn.isDeclaration())
      fn.setMetadata(RuntimeText, tag);
}

void addRuntimePadding(llvm::Module &module, unsigned bytes) {
  auto &ctx = module.getContext();
  auto *type = llvm::FunctionType::get(llvm::Type::getVoidTy(ctx), false);
  // Each volatile byte store is a few bytes of code on every target.
  auto *sink = new llvm::GlobalVariable(
      module, llvm::Type::getInt8Ty(ctx), false,
      llvm::GlobalValue::InternalLinkage,
      llvm::ConstantInt::get(llvm::Type::getInt8Ty(ctx), 0),
      "tsllvm_runtime_padding_sink");
  llvm::SmallVector<llvm::GlobalValue *, 2> used;
  for (bool cold : {false, true}) {
    auto *fn = llvm::Function::Create(type, llvm::GlobalValue::InternalLinkage,
                                      cold ? "tsllvm_runtime_padding_cold"
                                           : "tsllvm_runtime_padding");
    module.getFunctionList().push_front(fn);
    fn->addFnAttr(llvm::Attribute::NoInline);
    if (cold) {
      fn->addFnAttr(llvm::Attribute::Cold);
      fn->setSectionPrefix("unlikely");
    }
    llvm::IRBuilder<> builder(llvm::BasicBlock::Create(ctx, "", fn));
    for (unsigned i = 0; i < bytes / 8; ++i)
      builder.CreateStore(builder.getInt8(i), sink, /*isVolatile=*/true);
    builder.CreateRetVoid();
    used.push_back(fn);
  }
  llvm::appendToUsed(module, used);
}

// Emit program functions ahead of runtime functions, the first at a cache
// line. Program code then keeps its cache-line offsets when runtime code it
// does not call changes size. Cold functions of either kind still go to the
// linker's separate unlikely text.
void placeProgramText(llvm::Module &module) {
  unsigned kind = module.getContext().getMDKindID(RuntimeText);
  auto &functions = module.getFunctionList();
  llvm::SmallVector<llvm::Function *> runtime;
  for (llvm::Function &fn : module)
    if (fn.getMetadata(kind))
      runtime.push_back(&fn);
  for (llvm::Function *fn : runtime)
    functions.splice(functions.end(), functions, fn->getIterator());
  for (llvm::Function &fn : module) {
    if (fn.getMetadata(kind))
      break;
    if (fn.isDeclaration() || fn.hasFnAttribute(llvm::Attribute::Cold) ||
        fn.getSectionPrefix() || fn.hasSection())
      continue;
    fn.setAlignment(std::max(fn.getAlign().valueOrOne(), llvm::Align(64)));
    break;
  }
}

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

static void specializeLinkFeatureLoads(llvm::Module &module,
                                       llvm::GlobalVariable &flag,
                                       unsigned features) {
  if (!llvm::all_of(flag.users(), [](llvm::User *user) {
        return llvm::isa<llvm::LoadInst>(user);
      }))
    return;

  llvm::SmallSetVector<llvm::Function *, 32> changed;
  while (!flag.use_empty()) {
    auto *load = llvm::cast<llvm::LoadInst>(*flag.user_begin());
    changed.insert(load->getFunction());
    load->replaceAllUsesWith(llvm::ConstantInt::get(load->getType(), features));
    load->eraseFromParent();
  }
  flag.eraseFromParent();

  // Remove folded edges before the inliner builds its call graph. The same
  // cleanup at -O0 lets GlobalDCE drop unreferenced runtime handlers.
  llvm::FunctionAnalysisManager fam;
  llvm::PassBuilder pb;
  pb.registerFunctionAnalyses(fam);
  llvm::FunctionPassManager fpm;
  fpm.addPass(llvm::SCCPPass());
  fpm.addPass(llvm::InstSimplifyPass());
  fpm.addPass(llvm::SimplifyCFGPass());
  for (auto *fn : changed)
    fpm.run(*fn, fam);

  if (features != TSLLVM_LINK_ALL) {
    llvm::ModuleAnalysisManager mam;
    pb.registerModuleAnalyses(mam);
    llvm::GlobalDCEPass().run(module, mam);
  }
}

static void retainRegExpCompiler(llvm::Module &module) {
  const auto &triple = module.getTargetTriple();
  if (!triple.isOSLinux() || (triple.getArch() != llvm::Triple::x86_64 &&
                              triple.getArch() != llvm::Triple::aarch64))
    return;

  // The precompiled runtime uses a weak reference so mere retention of
  // generic dispatch does not extract the archive. The program contributes
  // the strong reference when it can observe dynamic pattern compilation.
  llvm::LLVMContext &ctx = module.getContext();
  auto *ptr = llvm::PointerType::get(ctx, 0);
  auto *i64 = llvm::Type::getInt64Ty(ctx);
  auto *type = llvm::FunctionType::get(
      llvm::Type::getInt32Ty(ctx),
      {ptr, i64, llvm::Type::getInt8Ty(ctx), ptr, i64, ptr}, false);
  auto *entry = llvm::cast<llvm::Constant>(
      module.getOrInsertFunction("tsllvm_regexp_compile_linked", type)
          .getCallee());
  if (auto *function = llvm::dyn_cast<llvm::Function>(entry))
    function->setLinkage(llvm::GlobalValue::ExternalLinkage);
  auto *root = new llvm::GlobalVariable(module, ptr, true,
                                        llvm::GlobalValue::PrivateLinkage,
                                        entry, "tsllvm.regexp.required");
  llvm::appendToUsed(module, {root});
}

std::string makeTargetMachine(const TsllvmCompileOptionsV1 &opts,
                              llvm::Module &mod,
                              std::unique_ptr<llvm::TargetMachine> &tm) {
  const llvm::Triple &triple = mod.getTargetTriple();
  std::string error;
  const llvm::Target *target =
      llvm::TargetRegistry::lookupTarget(triple, error);
  if (!target)
    return "no LLVM target for " + triple.str() + ": " + error;
  const llvm::DataLayout &layout = mod.getDataLayout();
  if (layout.getPointerSizeInBits() != 64 ||
      layout.getIndexSizeInBits(0) < TSV_POINTER_PAYLOAD_BITS ||
      layout.isNonIntegralAddressSpace(0))
    return "the tsllvm runtime requires 64-bit integral pointers with a "
           "48-bit address payload";

  std::optional<llvm::Reloc::Model> reloc;
  if (opts.relocationModel) {
    reloc = llvm::StringSwitch<std::optional<llvm::Reloc::Model>>(
                opts.relocationModel)
                .Case("static", llvm::Reloc::Static)
                .Case("pic", llvm::Reloc::PIC_)
                .Case("dynamic-no-pic", llvm::Reloc::DynamicNoPIC)
                .Case("ropi", llvm::Reloc::ROPI)
                .Case("rwpi", llvm::Reloc::RWPI)
                .Case("ropi-rwpi", llvm::Reloc::ROPI_RWPI)
                .Default(std::nullopt);
    if (!reloc)
      return std::string("unknown relocation model: ") + opts.relocationModel;
  } else if (mod.getPICLevel() != llvm::PICLevel::NotPIC) {
    reloc = llvm::Reloc::PIC_;
  }

  std::optional<llvm::CodeModel::Model> code;
  if (opts.codeModel) {
    code = llvm::StringSwitch<std::optional<llvm::CodeModel::Model>>(
               opts.codeModel)
               .Case("tiny", llvm::CodeModel::Tiny)
               .Case("small", llvm::CodeModel::Small)
               .Case("kernel", llvm::CodeModel::Kernel)
               .Case("medium", llvm::CodeModel::Medium)
               .Case("large", llvm::CodeModel::Large)
               .Default(std::nullopt);
    if (!code)
      return std::string("unknown code model: ") + opts.codeModel;
  }

  llvm::StringRef cpu = opts.cpu ? opts.cpu : "";
  // SSE4.1 rounds binary64 directly, including signed zeros and infinities.
  if (!opts.cpu && triple.getArch() == llvm::Triple::x86_64)
    cpu = "x86-64-v2";
  llvm::StringRef features = opts.features ? opts.features : "";
  if (!cpu.empty() || !features.empty()) {
    std::unique_ptr<llvm::MCSubtargetInfo> info(
        target->createMCSubtargetInfo(triple, "", ""));
    if (!info)
      return "the LLVM target does not support CPU or feature selection";
    if (!cpu.empty() && !info->isCPUStringValid(cpu))
      return "unknown target CPU for " + triple.str() + ": " + cpu.str();
    llvm::SmallVector<llvm::StringRef> entries;
    if (!features.empty())
      features.split(entries, ',');
    for (llvm::StringRef feature : entries) {
      if (feature.size() < 2 ||
          (feature.front() != '+' && feature.front() != '-') ||
          !llvm::any_of(info->getAllProcessorFeatures(), [&](const auto &kv) {
            return feature.drop_front() == kv.key();
          }))
        return "unknown or malformed target feature for " + triple.str() +
               ": " + feature.str();
    }
  }

  llvm::TargetOptions targetOpts;
  targetOpts.FunctionSections = targetOpts.DataSections =
      (opts.flags & TsllvmSections) != 0;
  if (auto *abi = llvm::dyn_cast_or_null<llvm::MDString>(
          mod.getModuleFlag("target-abi")))
    targetOpts.MCOptions.ABIName = abi->getString().str();
  auto speed =
      *llvm::CodeGenOpt::getLevel(opts.optLevel <= 3 ? opts.optLevel : 2);
  tm.reset(target->createTargetMachine(triple, cpu, features, targetOpts, reloc,
                                       code, speed));
  if (!tm)
    return "LLVM cannot create a target machine for " + triple.str();
  if (code)
    mod.setModuleFlag(llvm::Module::Error, "Code Model", *code);
  if (opts.relocationModel) {
    mod.setModuleFlag(llvm::Module::Min, "PIC Level",
                      *reloc == llvm::Reloc::PIC_ ? llvm::PICLevel::BigPIC
                                                  : llvm::PICLevel::NotPIC);
    mod.setModuleFlag(llvm::Module::Max, "PIE Level", llvm::PIELevel::Default);
  }
  return {};
}

void optimize(llvm::Module &mod, llvm::TargetMachine &tm,
              const TsllvmCompileOptionsV1 &opts) {
  llvm::PassInstrumentationCallbacks pic;
  llvm::StandardInstrumentations instruments(mod.getContext(), false);
  llvm::LoopAnalysisManager lam;
  llvm::FunctionAnalysisManager fam;
  llvm::CGSCCAnalysisManager cgam;
  llvm::ModuleAnalysisManager mam;
  // Match Clang's default vectorizer settings, including -Os and -Oz.
  llvm::PipelineTuningOptions tuning;
  const bool optimizeForSpeedOrSize = opts.optLevel >= 2;
  tuning.SLPVectorization = optimizeForSpeedOrSize && slpVectorize;
  tuning.LoopVectorization =
      optimizeForSpeedOrSize && opts.optLevel != 5 && loopVectorize;
  tuning.LoopInterleaving = optimizeForSpeedOrSize && loopInterleave;
  tuning.MergeFunctions |= opts.optLevel == 5 && mergeFunctions;
  llvm::PassBuilder pb(&tm, tuning, std::nullopt, &pic);
  if (opts.optLevel != 0 && (opts.flags & TsllvmHotColdSplitting))
    pb.registerOptimizerLastEPCallback([](llvm::ModulePassManager &mpm,
                                          llvm::OptimizationLevel,
                                          llvm::ThinOrFullLTOPhase) {
      mpm.addPass(llvm::HotColdSplittingPass());
    });
  instruments.registerCallbacks(pic, &mam);
  pb.registerModuleAnalyses(mam);
  pb.registerCGSCCAnalyses(cgam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cgam, mam);

  // LLVM 23 models -Os/-Oz as O2 with size attributes on definitions.
  if (opts.optLevel >= 4) {
    for (llvm::Function &fn : mod) {
      if (fn.isDeclaration() || fn.hasOptNone())
        continue;
      fn.addFnAttr(llvm::Attribute::OptimizeForSize);
      if (opts.optLevel == 5)
        fn.addFnAttr(llvm::Attribute::MinSize);
    }
  }
  auto level = static_cast<llvm::OptimizationLevel>(
      opts.optLevel <= 3 ? opts.optLevel : 2);
  llvm::ModulePassManager mpm = level == llvm::OptimizationLevel::O0
                                    ? pb.buildO0DefaultPipeline(level)
                                    : pb.buildPerModuleDefaultPipeline(level);
  if (level == llvm::OptimizationLevel::O0)
    mpm.addPass(llvm::GlobalDCEPass());
  if (opts.flags & TsllvmPrintPasses) {
    llvm::errs() << "LLVM pipeline: ";
    mpm.printPipeline(llvm::errs(), [&](llvm::StringRef name) {
      return pic.getPassNameForClassName(name);
    });
    llvm::errs() << '\n';
  }
  mpm.run(mod, mam);
  instruments.getTimePasses().print();
}

// Replace a guard result with a word other than the exception token and fold
// the tests of it.
void dropStackGuard(llvm::CallInst &call) {
  auto *passes = llvm::ConstantInt::get(call.getType(), 0);
  llvm::SmallSetVector<llvm::BasicBlock *, 2> blocks;
  auto operand = [&](llvm::Value *value) {
    return value == &call ? passes : llvm::dyn_cast<llvm::Constant>(value);
  };
  for (llvm::User *user : llvm::make_early_inc_range(call.users())) {
    auto *test = llvm::dyn_cast<llvm::ICmpInst>(user);
    auto *lhs = test ? operand(test->getOperand(0)) : nullptr;
    auto *rhs = test ? operand(test->getOperand(1)) : nullptr;
    auto *folded = lhs && rhs ? llvm::ConstantFoldCompareInstOperands(
                                    test->getPredicate(), lhs, rhs,
                                    call.getModule()->getDataLayout())
                              : nullptr;
    if (!folded)
      continue;
    for (llvm::User *testUser : test->users())
      if (auto *inst = llvm::dyn_cast<llvm::Instruction>(testUser))
        blocks.insert(inst->getParent());
    test->replaceAllUsesWith(folded);
    test->eraseFromParent();
  }
  call.replaceAllUsesWith(passes);
  call.eraseFromParent();
  for (llvm::BasicBlock *block : blocks)
    llvm::ConstantFoldTerminator(block, /*DeleteDeadConditions=*/true);
}

// Optimization may drop the overflow entry's constant result. The thunk
// returns the exception token, so a guard's slow path is a sibling call.
llvm::Function *overflowThunk(llvm::Function &overflow, llvm::Constant &token) {
  llvm::Module &mod = *overflow.getParent();
  llvm::StringRef name = "tsllvm_rt_stack_overflow_thunk";
  if (llvm::Function *thunk = mod.getFunction(name))
    return thunk;
  auto *type = llvm::FunctionType::get(token.getType(), false);
  auto *thunk = llvm::Function::Create(type, llvm::GlobalValue::InternalLinkage,
                                       name, mod);
  thunk->addFnAttr(llvm::Attribute::Cold);
  thunk->addFnAttr(llvm::Attribute::NoInline);
  thunk->addFnAttr(llvm::Attribute::NoUnwind);
  if (auto cpu = overflow.getFnAttribute("target-cpu"); cpu.isValid())
    thunk->addFnAttr(cpu);
  if (auto features = overflow.getFnAttribute("target-features");
      features.isValid())
    thunk->addFnAttr(features);
  llvm::IRBuilder<> builder(
      llvm::BasicBlock::Create(mod.getContext(), "", thunk));
  builder.CreateCall(&overflow)->setCallingConv(overflow.getCallingConv());
  builder.CreateRet(&token);
  return thunk;
}

// The first stack guard of a function's entry block, if any. Only it can
// become a check that returns the exception token from the function itself.
llvm::CallInst *entryGuard(llvm::Function &fn, llvm::Function &guard) {
  for (llvm::Instruction &inst : fn.getEntryBlock())
    if (auto *call = llvm::dyn_cast<llvm::CallInst>(&inst);
        call && call->getCalledOperand() == &guard)
      return call;
  return nullptr;
}

// Choose the guards to keep: one per call-graph cycle. The graph has the
// module's defined functions. An indirect call may reach any function of its
// type whose address is taken. A call to a declaration may reach the functions
// whose addresses were passed to declarations, except for registrations that
// run later on another stack. A cycle that has no candidate (a function with an
// entry guard) is runtime recursion with its own depth checks.
//
// Removing one candidate from each cyclic strongly connected component and
// repeating until no cyclic component has a candidate leaves every cycle
// through a candidate passing through a kept one. Recursion then checks the
// stack at least once per turn, and acyclic chains between checks are bounded
// by the program text and covered by the reserve.
llvm::DenseSet<llvm::Function *>
guardsToKeep(llvm::Module &mod, llvm::Function &guard,
             const llvm::SetVector<llvm::Function *> &candidates) {
  std::vector<llvm::Function *> nodes;
  llvm::DenseMap<llvm::Function *, unsigned> index;
  for (llvm::Function &fn : mod)
    if (!fn.isDeclaration()) {
      index[&fn] = nodes.size();
      nodes.push_back(&fn);
    }
  // Virtual nodes stand for the targets of an indirect call of each function
  // type, and for a callback from a declaration.
  llvm::DenseMap<llvm::FunctionType *, unsigned> indirect;
  for (llvm::Function *fn : nodes)
    if (fn->hasAddressTaken(nullptr, /*IgnoreCallbackUses=*/false,
                            /*IgnoreAssumeLikeCalls=*/true,
                            /*IgnoreLLVMUsed=*/true))
      indirect.try_emplace(fn->getFunctionType(), 0);
  unsigned count = nodes.size();
  for (auto &entry : indirect)
    entry.second = count++;
  const unsigned external = count++;
  std::vector<llvm::SmallVector<unsigned, 4>> edges(count);
  auto deferred = [](llvm::StringRef name) {
    return name == "pthread_create" || name == "atexit" ||
           name == "at_quick_exit" || name == "sigaction" || name == "signal";
  };
  llvm::SmallSetVector<unsigned, 8> externalTargets;
  for (llvm::Function *fn : nodes) {
    llvm::SmallSetVector<unsigned, 8> out;
    for (llvm::Instruction &inst : llvm::instructions(*fn)) {
      auto *call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if (!call || call->getCalledOperand() == &guard)
        continue;
      auto *callee = llvm::dyn_cast<llvm::Function>(
          call->getCalledOperand()->stripPointerCasts());
      if (!callee) {
        // A call through a pointer of another type than its target is
        // undefined, so the call's own type selects its targets.
        if (auto it = indirect.find(call->getFunctionType());
            it != indirect.end())
          out.insert(it->second);
        continue;
      }
      if (callee->isIntrinsic())
        continue;
      if (!callee->isDeclaration()) {
        out.insert(index[callee]);
        continue;
      }
      out.insert(external);
      if (deferred(callee->getName()))
        continue;
      for (llvm::Value *arg : call->args())
        if (auto *target =
                llvm::dyn_cast<llvm::Function>(arg->stripPointerCasts());
            target && !target->isDeclaration())
          externalTargets.insert(index[target]);
    }
    edges[index[fn]].append(out.begin(), out.end());
  }
  for (llvm::Function *fn : nodes)
    if (auto it = indirect.find(fn->getFunctionType());
        it != indirect.end() &&
        fn->hasAddressTaken(nullptr, /*IgnoreCallbackUses=*/false,
                            /*IgnoreAssumeLikeCalls=*/true,
                            /*IgnoreLLVMUsed=*/true))
      edges[it->second].push_back(index[fn]);
  edges[external].append(externalTargets.begin(), externalTargets.end());

  std::vector<bool> isCandidate(count), removed(count);
  for (llvm::Function *fn : candidates)
    isCandidate[index[fn]] = true;
  llvm::DenseSet<llvm::Function *> kept;
  // Iterative Tarjan over the nodes not yet removed.
  std::vector<int> order(count), low(count);
  std::vector<bool> onStack(count);
  std::vector<unsigned> stack;
  for (bool changed = true; changed;) {
    changed = false;
    std::fill(order.begin(), order.end(), -1);
    std::fill(onStack.begin(), onStack.end(), false);
    int next = 0;
    for (unsigned root = 0; root < count; ++root) {
      if (removed[root] || order[root] >= 0)
        continue;
      std::vector<std::pair<unsigned, unsigned>> work{{root, 0}};
      order[root] = low[root] = next++;
      stack.push_back(root);
      onStack[root] = true;
      while (!work.empty()) {
        auto &[node, edge] = work.back();
        if (edge < edges[node].size()) {
          unsigned to = edges[node][edge++];
          if (removed[to])
            continue;
          if (order[to] < 0) {
            order[to] = low[to] = next++;
            stack.push_back(to);
            onStack[to] = true;
            work.push_back({to, 0});
          } else if (onStack[to]) {
            low[node] = std::min(low[node], order[to]);
          }
          continue;
        }
        const unsigned done = node;
        work.pop_back();
        if (!work.empty())
          low[work.back().first] = std::min(low[work.back().first], low[done]);
        if (low[done] != order[done])
          continue;
        // Pop the component rooted at `done`.
        llvm::SmallVector<unsigned, 8> component;
        unsigned member;
        do {
          member = stack.back();
          stack.pop_back();
          onStack[member] = false;
          component.push_back(member);
        } while (member != done);
        const bool cyclic =
            component.size() > 1 || llvm::is_contained(edges[done], done);
        if (!cyclic)
          continue;
        // Keep the candidate with the most callers inside the component.
        llvm::DenseMap<unsigned, unsigned> callers;
        llvm::DenseSet<unsigned> inside(component.begin(), component.end());
        for (unsigned from : component)
          for (unsigned to : edges[from])
            if (inside.contains(to))
              ++callers[to];
        std::optional<unsigned> best;
        for (unsigned candidate : component)
          if (isCandidate[candidate] &&
              (!best || callers[candidate] > callers[*best]))
            best = candidate;
        if (!best)
          continue;
        removed[*best] = true;
        kept.insert(nodes[*best]);
        changed = true;
      }
    }
  }
  return kept;
}

// Where an entry guard's check goes. A check returns the exception token
// from the function, which is only the same as failing at entry while the
// function has done nothing observable. So the check moves forward from the
// guard across instructions without side effects and into blocks that only
// this path enters. It stops before the first instruction with a side effect
// (any call) or at a branch to a block with other predecessors. A path that
// returns first needs no check: the base case of a recursion does not pay.
// More than a few points fall back to the guard's own position.
llvm::SmallVector<llvm::Instruction *, 4>
checkPoints(llvm::Instruction &start) {
  auto pure = [](llvm::Instruction &inst) {
    return !inst.mayHaveSideEffects() && !llvm::isa<llvm::CallBase>(inst) &&
           !llvm::isa<llvm::AllocaInst>(inst);
  };
  llvm::SmallVector<llvm::Instruction *, 4> points;
  llvm::SmallVector<llvm::Instruction *, 8> work{&start};
  llvm::SmallPtrSet<llvm::BasicBlock *, 8> seen{start.getParent()};
  while (!work.empty()) {
    llvm::Instruction *inst = work.pop_back_val();
    while (!inst->isTerminator() && pure(*inst))
      inst = inst->getNextNode();
    if (!inst->isTerminator()) {
      points.push_back(inst);
    } else if (llvm::isa<llvm::BranchInst, llvm::SwitchInst>(inst)) {
      llvm::SmallVector<llvm::BasicBlock *, 4> next;
      bool join = false;
      for (llvm::BasicBlock *successor : llvm::successors(inst)) {
        // A shared return block that does nothing else needs no check.
        if (llvm::isa<llvm::ReturnInst, llvm::UnreachableInst>(
                successor->getTerminator()) &&
            llvm::all_of(
                llvm::make_range(successor->getFirstNonPHIIt(),
                                 successor->getTerminator()->getIterator()),
                pure))
          continue;
        if (successor->getSinglePredecessor() != inst->getParent() ||
            !seen.insert(successor).second)
          join = true;
        else
          next.push_back(successor);
      }
      // A join or loop: check before leaving this block.
      if (join)
        points.push_back(inst);
      else
        for (llvm::BasicBlock *successor : next)
          work.push_back(&*successor->getFirstNonPHIIt());
    } else if (!llvm::isa<llvm::ReturnInst, llvm::UnreachableInst>(inst)) {
      points.push_back(inst);
    }
    if (points.size() > 2 || seen.size() > 16)
      return {&start};
  }
  return points;
}

// Stack guards stay calls through optimization, so inlining a guarded
// function does not copy its check into the caller. A function keeps the
// first guard of its entry block only if guardsToKeep chose it. A kept guard
// becomes an inline limit check whose slow path calls the overflow entry and
// returns, so the fast path needs no frame of its own. Every other guard is
// folded away.
void expandStackGuards(llvm::Module &mod, bool executable, bool wholeProgram) {
  llvm::Function *guard = mod.getFunction("tsllvm_rt_stack_guard");
  if (!guard)
    return;
  const auto &layout = mod.getDataLayout();
  auto *limit = mod.getGlobalVariable("tsllvm_rt_stack_limit", true);
  llvm::Function *overflow = mod.getFunction("tsllvm_rt_stack_overflow");
  // An executable's own thread-local block is at a fixed offset.
  if (limit && executable && limit->hasLocalLinkage() &&
      mod.getTargetTriple().isOSBinFormatELF())
    limit->setThreadLocalMode(llvm::GlobalValue::LocalExecTLSModel);
  const bool inlineCheck =
      limit && limit->isThreadLocal() &&
      limit->getValueType()->isIntegerTy(layout.getPointerSizeInBits()) &&
      overflow && overflow->arg_empty();
  llvm::MapVector<llvm::Function *, llvm::SmallVector<llvm::CallInst *, 1>>
      sites;
  for (llvm::User *user : guard->users())
    if (auto *call = llvm::dyn_cast<llvm::CallInst>(user);
        call && call->getCalledOperand() == guard)
      sites[call->getFunction()].push_back(call);
  llvm::SetVector<llvm::Function *> candidates;
  for (auto &[fn, calls] : sites)
    if (entryGuard(*fn, *guard))
      candidates.insert(fn);
  // Without the whole program (a library, or a runtime linked separately),
  // callers outside the module are unknown: keep every entry guard of a
  // function that calls out.
  llvm::DenseSet<llvm::Function *> keep;
  if (wholeProgram)
    keep = guardsToKeep(mod, *guard, candidates);
  else
    for (llvm::Function *fn : candidates)
      if (llvm::any_of(llvm::instructions(*fn), [&](auto &inst) {
            auto *call = llvm::dyn_cast<llvm::CallBase>(&inst);
            if (!call || call->getCalledOperand() == guard)
              return false;
            auto *callee = call->getCalledFunction();
            return !callee || !callee->isIntrinsic();
          }))
        keep.insert(fn);
  for (auto &[fn, calls] : sites) {
    llvm::CallInst *kept =
        keep.contains(fn) ? entryGuard(*fn, *guard) : nullptr;
    // The guard's caller compares its result with the exception token.
    llvm::Constant *token = nullptr;
    if (kept)
      for (llvm::User *user : kept->users())
        if (auto *test = llvm::dyn_cast<llvm::ICmpInst>(user))
          token = llvm::dyn_cast<llvm::Constant>(
              test->getOperand(test->getOperand(0) == kept ? 1 : 0));
    if (kept && inlineCheck && token &&
        fn->getReturnType() == token->getType()) {
      auto &ctx = fn->getContext();
      auto *slow = llvm::BasicBlock::Create(ctx, "stack.overflow", fn);
      llvm::IRBuilder<> builder(slow);
      builder.SetCurrentDebugLocation(kept->getDebugLoc());
      auto *thrown = builder.CreateCall(overflowThunk(*overflow, *token));
      thrown->setTailCall();
      builder.CreateRet(thrown);
      // The guard's own exception test folds away first.
      llvm::BasicBlock *entry = kept->getParent();
      llvm::Instruction *before = kept->getPrevNode();
      llvm::erase(calls, kept);
      dropStackGuard(*kept);
      llvm::Instruction &start =
          before ? *before->getNextNode() : entry->front();
      kept = nullptr;
      for (llvm::Instruction *point : checkPoints(start)) {
        llvm::BasicBlock *head = point->getParent();
        llvm::BasicBlock *body = head->splitBasicBlock(point, "stack.ok");
        head->getTerminator()->eraseFromParent();
        builder.SetInsertPoint(head);
        auto *address = builder.CreateThreadLocalAddress(limit);
        auto *bound = builder.CreateLoad(limit->getValueType(), address);
        auto *stack = builder.CreateIntrinsic(llvm::Intrinsic::stackaddress,
                                              {builder.getPtrTy()}, {});
        auto *below = builder.CreateICmpULT(
            builder.CreatePtrToInt(stack, bound->getType()), bound);
        builder.CreateCondBr(
            below, slow, body,
            llvm::MDBuilder(ctx).createUnlikelyBranchWeights());
      }
    }
    for (llvm::CallInst *call : calls)
      if (call != kept)
        dropStackGuard(*call);
  }
  if (guard->use_empty() && guard->hasLocalLinkage())
    guard->eraseFromParent();
}

} // namespace

std::string loadRuntime(const TsllvmCompileOptionsV1 &opts,
                        llvm::StringRef bitcode, bool separateRuntime,
                        llvm::LLVMContext &llctx,
                        std::unique_ptr<llvm::Module> &mod,
                        std::unique_ptr<llvm::TargetMachine> &tm) {
  auto buffer =
      llvm::MemoryBuffer::getMemBuffer(bitcode, "tsllvm_rt.bc",
                                       /*RequiresNullTerminator=*/false);
  auto runtime =
      separateRuntime
          ? llvm::getOwningLazyBitcodeModule(std::move(buffer), llctx)
          : llvm::parseBitcodeFile(buffer->getMemBufferRef(), llctx);
  if (!runtime)
    return "invalid runtime bitcode: " + llvm::toString(runtime.takeError());
  mod = std::move(*runtime);
  const auto &triple = mod->getTargetTriple();
  const auto &layout = mod->getDataLayout();
  if (triple.str().empty() ||
      (opts.target &&
       triple.normalize() != llvm::Triple::normalize(opts.target)))
    return "runtime target mismatch: expected " +
           std::string(opts.target ? opts.target : "a target triple") +
           ", found " + triple.str();
  if (auto msg = makeTargetMachine(opts, *mod, tm); !msg.empty())
    return msg;
  if (layout.isDefault() || !tm->isCompatibleDataLayout(layout))
    return "runtime data layout mismatch for " + triple.str() + ": expected " +
           tm->createDataLayout().getStringRepresentation() + ", found " +
           layout.getStringRepresentation();

  return {};
}

int compileLLVM(std::unique_ptr<llvm::Module> program,
                std::unique_ptr<llvm::Module> &mod, llvm::TargetMachine &tm,
                const RuntimeBitcode &bitcode,
                const InitialLinkDemand &initialDemand,
                const PrimitiveLocaleDemand &primitiveLocaleDemand,
                bool regexpRequired, bool separateRuntime,
                const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer,
                TsllvmPhaseTimings *timings, uint32_t *requirements,
                char **error) {
  auto &llctx = mod->getContext();
  unsigned linkFeatures = initialDemand.features;
  const bool linkDecimal = !separateRuntime && bitcode.decimal.size &&
                           (linkFeatures & TSLLVM_LINK_DECIMAL_PARSER);
  if (opts.flags & TsllvmVerbose)
    llvm::errs() << "tsllvm: decimal parser uses "
                 << (linkDecimal ? "fast-float" : "scalar") << " ("
                 << (separateRuntime || !bitcode.decimal.size
                         ? "provider unavailable"
                         : (linkDecimal ? "provider requested"
                                        : "provider not requested"))
                 << ")\n";
  if (!linkDecimal)
    linkFeatures &= ~TSLLVM_LINK_DECIMAL_PARSER;
  if (program->getTargetTriple() != mod->getTargetTriple() ||
      program->getDataLayout() != mod->getDataLayout())
    return fail(error,
                "lowered program target attributes disagree with the runtime");
  if (initialDemand.dateLocale && !installDateLocaleProvider(*program))
    return fail(error,
                "missing program entry for the native Date locale provider");
  if (!installPrimitiveLocaleProviders(*program, primitiveLocaleDemand.numbers,
                                       primitiveLocaleDemand.collator,
                                       primitiveLocaleDemand.uppercase))
    return fail(error,
                "missing program entry for native primitive locale methods");
  if (auto msg = verifyIntrinsicABI(*mod, *program); !msg.empty())
    return fail(error, msg);
  if (auto msg = bindHeapPollABI(*mod, *program); !msg.empty())
    return fail(error, msg);
  const bool hasProgramHeapRoots =
      !(opts.flags & TsllvmLibrary) && emitProgramHeapRoots(*program);
  llvm::StringRef targetCPU = tm.getTargetCPU();
  if (opts.cpu || opts.features ||
      mod->getTargetTriple().getArch() == llvm::Triple::x86_64) {
    auto setProgramTarget = [&](llvm::Function &fn) {
      if (!targetCPU.empty())
        fn.addFnAttr("target-cpu", targetCPU);
      if (opts.features)
        fn.addFnAttr("target-features", opts.features);
    };
    for (llvm::Function &fn : *program)
      if (!fn.isDeclaration())
        setProgramTarget(fn);
    // The bitcode entry wrapper is part of the linked program. Give it the
    // program target so it can still inline the generated initialization.
    if (!separateRuntime && !opts.cpu && targetCPU == "x86-64-v2") {
      if (auto *entry = mod->getFunction("main")) {
        entry->removeFnAttr("target-features");
        setProgramTarget(*entry);
      }
    }
  }
  std::optional<SpecializationCensus> census;
  if (opts.flags & TsllvmPrintSpecialization) {
    census.emplace();
    census->tagProgram(*program);
  }
  timer.begin(timings ? &timings->runtime_link : nullptr);
  llvm::GlobalVariable *featureFlag = nullptr;
  if (separateRuntime) {
    if (opts.optLevel == 2) {
      auto imported = tsllvm::importRuntime(*program, std::move(mod));
      if (!imported)
        return fail(error, "importing runtime bitcode failed: " +
                               llvm::toString(imported.takeError()));
      stage(opts,
            std::to_string(*imported) + " runtime definitions for inlining");
    }
    // The bitcode supplies the target ABI. The system linker resolves the
    // runtime declarations against the native object built for that ABI.
    mod = std::move(program);
    if (regexpRequired)
      retainRegExpCompiler(*mod);
  } else {
    stage(opts, "link runtime bitcode");
    if (runtimePadding)
      addRuntimePadding(*mod, runtimePadding);
    markRuntimeText(*mod);
    if (llvm::Linker::linkModules(*mod, std::move(program)))
      return fail(error, "linking the runtime failed");
    if (hasProgramHeapRoots && mod->getTargetTriple().isMacOSX()) {
      auto *slot = mod->getGlobalVariable(MacProgramHeapRootBinding);
      auto *roots = mod->getFunction(ProgramHeapRoots);
      if (!slot || !slot->getValueType()->isPointerTy() || !roots)
        return fail(error, "missing Mach-O program heap root binding");
      slot->setInitializer(roots);
      slot->setConstant(true);
    }
    featureFlag = mod->getGlobalVariable("tsllvm_rt_link_features");
    if (!featureFlag || !featureFlag->getValueType()->isIntegerTy(32) ||
        !featureFlag->hasInitializer())
      return fail(error, "missing runtime link feature flags");
    linkFeatures = regexpRequired ? linkFeatures | TSLLVM_LINK_REGEXP_COMPILER
                                  : linkFeatures & ~TSLLVM_LINK_REGEXP_COMPILER;
    featureFlag->setInitializer(
        llvm::ConstantInt::get(featureFlag->getValueType(), linkFeatures));
    featureFlag->setConstant(true);
    auto *realmRoots = mod->getGlobalVariable("tsllvm_rt_realm_roots");
    auto *rootValues = llvm::ConstantDataArray::get(
        llctx, llvm::ArrayRef<uint8_t>(initialDemand.bindings.data(),
                                       initialDemand.bindings.size()));
    if (!realmRoots || !realmRoots->hasInitializer() ||
        realmRoots->getValueType() != rootValues->getType())
      return fail(error, "missing runtime realm binding flags");
    realmRoots->setInitializer(rootValues);
    realmRoots->setConstant(true);
  }
  auto linkProvider = [&](const char *data, size_t length,
                          llvm::StringRef name) -> llvm::Error {
    auto buffer =
        llvm::MemoryBuffer::getMemBuffer(llvm::StringRef(data, length), name,
                                         /*RequiresNullTerminator=*/false);
    auto provider = llvm::parseBitcodeFile(buffer->getMemBufferRef(), llctx);
    if (!provider)
      return provider.takeError();
    markRuntimeText(**provider);
    if (llvm::Linker::linkModules(*mod, std::move(*provider)))
      return llvm::createStringError("could not link bitcode");
    return llvm::Error::success();
  };
  if (!separateRuntime && bitcode.simdutf.size &&
      (linkFeatures & (TSLLVM_LINK_WEB_TEXT | TSLLVM_LINK_WEB_TEXT_DECODER))) {
    if (auto err = linkProvider(bitcode.simdutf.data, bitcode.simdutf.size,
                                "tsllvm_simdutf.bc"))
      return fail(error, "linking the text provider failed: " +
                             llvm::toString(std::move(err)));
  }
  if (linkDecimal) {
    if (auto err = linkProvider(bitcode.decimal.data, bitcode.decimal.size,
                                "tsllvm_decimal.bc"))
      return fail(error, "linking the decimal parser failed: " +
                             llvm::toString(std::move(err)));
  }
  if (!separateRuntime && (linkFeatures & TSLLVM_LINK_TEMPORAL)) {
    if (auto err = linkProvider(bitcode.temporal.data, bitcode.temporal.size,
                                "tsllvm_temporal.bc"))
      return fail(error, "linking the Temporal provider failed: " +
                             llvm::toString(std::move(err)));
  }
  const bool library = opts.flags & TsllvmLibrary;
  if (opts.flags & (TsllvmDebugLineTables | TsllvmDebugFull))
    anchorRuntimeEntryDebugInfo(*mod);
  if (opts.flags & TsllvmFlushNativeStdio) {
    // Constructors in explicitly linked native inputs can buffer stdio
    // output before main. Publish it before the first direct console write.
    auto *main = mod->getFunction(library ? "tsjs_main" : "main");
    auto *flush = mod->getFunction("tsllvm_rt_flush_native_stdio");
    if (!main || main->isDeclaration() || !flush)
      return fail(error, "missing runtime entry points for native stdio");
    llvm::IRBuilder<> entry(&main->getEntryBlock().front());
    if (auto *scope = main->getSubprogram())
      entry.SetCurrentDebugLocation(llvm::DILocation::get(llctx, 0, 0, scope));
    entry.CreateCall(flush);
  }
  const llvm::StringRef entryName = separateRuntime ? "tsjs_main" : "main";
  if (separateRuntime) {
    auto *entry = mod->getFunction(entryName);
    if (!entry || entry->isDeclaration())
      return fail(error,
                  "missing program entry point for the precompiled runtime");
    entry->setVisibility(llvm::GlobalValue::HiddenVisibility);
  }
  llvm::internalizeModule(*mod, [&](const llvm::GlobalValue &gv) {
    if (library)
      return gv.getName().starts_with("tsllvm_c_");
    return gv.getName() == entryName ||
           (separateRuntime && hasProgramHeapRoots &&
            gv.getName() == ProgramHeapRoots);
  });
  if (featureFlag)
    specializeLinkFeatureLoads(*mod, *featureFlag, linkFeatures);
  std::string verify;
  llvm::raw_string_ostream verifyStream(verify);
  if (llvm::verifyModule(*mod, &verifyStream))
    return fail(error, "invalid LLVM IR:\n" + verify);

  timer.begin(timings ? &timings->llvm_opt : nullptr);
  stage(opts, "optimize LLVM IR");
  bool previousTiming = llvm::TimePassesIsEnabled;
  if (opts.flags & TsllvmTimePasses)
    llvm::TimePassesIsEnabled = true;
  llvm::scope_exit reportTiming([&] {
    if (llvm::TimePassesIsEnabled)
      llvm::reportAndResetTimings();
    llvm::TimePassesIsEnabled = previousTiming;
  });
  if (census) {
    census->tagLinked(*mod);
    auto previous = llctx.getDiagnosticHandler();
    llctx.setDiagnosticHandler(census->handler());
    optimize(*mod, tm, opts);
    llctx.setDiagnosticHandler(std::move(previous));
    census->report(*mod, llvm::errs());
  } else {
    optimize(*mod, tm, opts);
  }
  expandStackGuards(*mod, !library, !library && !separateRuntime);
  if (requirements) {
    *requirements |= programIntlRequirements(*mod);
    const auto *compiler = mod->getFunction("tsllvm_regexp_compile_linked");
    if (compiler && !compiler->hasExternalWeakLinkage() &&
        !compiler->use_empty())
      *requirements |= TsllvmLink_regexp_compiler;
  }
  timer.begin(timings ? &timings->codegen : nullptr);
  placeProgramText(*mod);

  if (auto msg = emitLLVM(*mod, tm, opts, timer); !msg.empty())
    return fail(error, msg);
  return 0;
}

} // namespace tsllvm::backend
