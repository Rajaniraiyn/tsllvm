// In-process code generation: lower dyn MLIR, link the runtime bitcode,
// internalize everything except main, then optimize the program as one module.

#include "BackendOptions.h"
#include "RuntimeImport.h"
#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"
#include "tsllvm/InitAll.h"
#include "tsllvm_builtin_module_ids.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_layout.h"
#include "tsllvm_link_features.h"
#include "tsllvm_realm_bindings.h"
#include "tsllvm_value.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/LLVMIR/Transforms/Passes.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Interfaces/ControlFlowInterfaces.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/Pass.h"
#include "mlir/Pass/PassInstrumentation.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Pass/PassRegistry.h"
#include "mlir/Support/Timing.h"
#include "mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Export.h"
#include "mlir/Transforms/Passes.h"

#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Attributes.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DIBuilder.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/LegacyPassManager.h"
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
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/ToolOutputFile.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Transforms/IPO/GlobalDCE.h"
#include "llvm/Transforms/IPO/HotColdSplitting.h"
#include "llvm/Transforms/IPO/Internalize.h"
#include "llvm/Transforms/Scalar/InstSimplifyPass.h"
#include "llvm/Transforms/Scalar/SCCP.h"
#include "llvm/Transforms/Scalar/SimplifyCFG.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"

#include <array>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace {

llvm::cl::opt<bool> slpVectorize("tsllvm-slp-vectorize", llvm::cl::init(true),
                                 llvm::cl::Hidden);
llvm::cl::opt<bool> loopVectorize("tsllvm-loop-vectorize", llvm::cl::init(true),
                                  llvm::cl::Hidden);
llvm::cl::opt<bool> loopInterleave("tsllvm-loop-interleave",
                                   llvm::cl::init(true), llvm::cl::Hidden);
llvm::cl::opt<bool> mergeFunctions("tsllvm-merge-functions",
                                   llvm::cl::init(true), llvm::cl::Hidden);

#include "DebugInfo.inc"
#include "IntrinsicABI.inc"
#include "ProgramHeapRoots.inc"
#include "ProgramReachability.inc"
#include "RegExpReachability.inc"
#include "RuntimeColdABI.inc"

#include "DateLocaleReachability.inc"
#include "IntlReachability.inc"
#include "PrimitiveLocaleReachability.inc"

#include "LinkDemand.inc"

class PhaseTimer {
  using Clock = std::chrono::steady_clock;
  uint64_t *elapsed = nullptr;
  Clock::time_point start;

public:
  void begin(uint64_t *field) {
    finish();
    elapsed = field;
    if (elapsed)
      start = Clock::now();
  }

  void finish() {
    if (elapsed) {
      *elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(
                      Clock::now() - start)
                      .count();
      elapsed = nullptr;
    }
  }

  ~PhaseTimer() { finish(); }
};

int fail(char **error, llvm::StringRef msg) {
  if (error) {
    *error = static_cast<char *>(std::malloc(msg.size() + 1));
    if (*error) {
      std::memcpy(*error, msg.data(), msg.size());
      (*error)[msg.size()] = '\0';
    }
  }
  return 1;
}

llvm::StringRef optName(llvm::StringRef arg) {
  return arg.ltrim("-").split('=').first;
}

// LLVM's command-line registry is process-global. Serialize its users and
// reject changed options after the first parse, including after a parse error.
std::string configureBackend(const TsllvmCompileOptionsV1 &opts) {
  static const bool registered = [] {
    llvm::InitializeAllTargetInfos();
    llvm::InitializeAllTargets();
    llvm::InitializeAllTargetMCs();
    llvm::InitializeAllAsmPrinters();
    tsllvm::registerAllPasses();
    mlir::registerMLIRContextCLOptions();
    mlir::registerPassManagerCLOptions();
    mlir::registerDefaultTimingManagerCLOptions();
    return true;
  }();
  (void)registered;

  if (opts.argumentCount >= INT_MAX)
    return "too many backend arguments";
  std::vector<std::string> args;
  args.reserve(opts.argumentCount);
  for (size_t i = 0; i < opts.argumentCount; ++i)
    args.emplace_back(opts.arguments[i]);
  static std::optional<std::vector<std::string>> parsed;
  static bool valid = false;
  if (parsed) {
    if (!valid)
      return "LLVM command-line parsing already failed in this process";
    if (*parsed != args)
      return "LLVM command-line options cannot change within a process";
    return {};
  }
  if (args.empty())
    return {};

  std::vector<const char *> argv{"tsllvm"};
  for (const std::string &arg : args) {
    llvm::StringRef name = optName(arg);
    // Response files can introduce implicit flags. Built-in help and version
    // options call exit() even when ParseCommandLineOptions has an error
    // stream.
    if (llvm::StringRef(arg).starts_with("@") || name == "help" ||
        name == "help-hidden" || name == "help-list" ||
        name == "help-list-hidden" || name == "version")
      return "unsupported backend argument: " + arg;
    argv.push_back(arg.c_str());
  }
  std::string errors;
  llvm::raw_string_ostream err(errors);
  valid = llvm::cl::ParseCommandLineOptions(argv.size(), argv.data(), "", &err);
  parsed = std::move(args);
  return valid ? std::string() : "invalid MLIR/LLVM options:\n" + errors;
}

void stage(const TsllvmCompileOptionsV1 &opts, llvm::StringRef message) {
  if (opts.flags & TsllvmVerbose)
    llvm::errs() << "tsllvm: " << message << '\n';
}

// ToolOutputFile removes incomplete artifacts when writing or emission fails.
std::string
writeArtifact(const char *path,
              llvm::function_ref<std::string(llvm::raw_fd_ostream &)> write) {
  std::error_code ec;
  llvm::ToolOutputFile file(path, ec, llvm::sys::fs::OF_None);
  if (ec)
    return std::string(path) + ": " + ec.message();
  std::string error = write(file.os());
  file.os().close();
  if (auto ec = file.os().error()) {
    file.os().clear_error();
    return std::string(path) + ": " + ec.message();
  }
  if (error.empty())
    file.keep();
  return error;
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

std::string emitNative(llvm::Module &mod, llvm::TargetMachine &tm,
                       const char *path, llvm::CodeGenFileType type) {
  return writeArtifact(path, [&](llvm::raw_fd_ostream &out) -> std::string {
    llvm::legacy::PassManager codegen;
    if (tm.addPassesToEmitFile(codegen, out, nullptr, type))
      return std::string(path) + ": LLVM target cannot emit this file type";
    codegen.run(mod);
    return {};
  });
}

} // namespace

extern "C" void tsllvm_free(char *p) { std::free(p); }

// Returns 0 on success. On failure, free *error with tsllvm_free.
extern "C" int tsllvm_compile(const char *mlirText, size_t mlirLen,
                              const char *runtimeBitcode, size_t runtimeLen,
                              const char *simdutfBitcode, size_t simdutfLen,
                              const char *decimalBitcode, size_t decimalLen,
                              const TsllvmCompileOptionsV1 *options,
                              TsllvmPhaseTimings *timings,
                              uint32_t *requirements, char **error) {
  if (!options || options->version != 1 || options->optLevel > 5)
    return fail(error, "invalid backend options version or optimization level");
  const auto &opts = *options;
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  PhaseTimer timer;
  timer.begin(timings ? &timings->mlir_parse : nullptr);
  if (auto msg = configureBackend(opts); !msg.empty())
    return fail(error, msg);

  std::string diags;
  llvm::raw_string_ostream diagStream(diags);
  mlir::DialectRegistry registry;
  tsllvm::registerAllDialects(registry);
  mlir::registerBuiltinDialectTranslation(registry);
  mlir::registerLLVMDialectTranslation(registry);
  mlir::MLIRContext ctx(registry);
  ctx.loadAllAvailableDialects();
  mlir::ScopedDiagnosticHandler handler(&ctx, [&](mlir::Diagnostic &d) {
    diagStream << d.getLocation() << ": " << d << "\n";
    return mlir::success();
  });

  stage(opts, "parse and lower MLIR");
  auto module = mlir::parseSourceString<mlir::ModuleOp>(
      llvm::StringRef(mlirText, mlirLen), &ctx, "program.mlir");
  if (!module)
    return fail(error, "invalid MLIR from the front end:\n" + diags);

  timer.finish();
  const bool emitsLLVM =
      opts.llvmIR || opts.bitcode || opts.assembly || opts.object;
  const bool separateRuntime = opts.flags & TsllvmSeparateRuntime;
  const bool closedWorld =
      !opts.pipeline &&
      !(opts.flags & (TsllvmKeepBuiltins | TsllvmFlushNativeStdio));
  bool regexpRequired = true;
  const bool pruneRuntime = emitsLLVM && !separateRuntime && closedWorld;
  const auto initialDemand = collectInitialLinkDemand(
      *module, pruneRuntime, pruneRuntime && opts.optLevel, closedWorld,
      emitsLLVM);
  unsigned linkFeatures = initialDemand.features;
  const bool linkDecimal = !separateRuntime && decimalLen &&
                           (linkFeatures & TSLLVM_LINK_DECIMAL_PARSER);
  if (!linkDecimal)
    linkFeatures &= ~TSLLVM_LINK_DECIMAL_PARSER;
  const auto &realmBindings = initialDemand.bindings;
  PrimitiveLocaleDemand primitiveLocaleDemand;
  if (requirements) {
    *requirements = initialDemand.normalization ? TsllvmLink_normalization : 0;
    if (separateRuntime)
      *requirements |= TsllvmLink_precompiled_runtime;
  }

  const auto tripleAttr = mlir::LLVM::LLVMDialect::getTargetTripleAttrName();
  const auto layoutAttr = mlir::LLVM::LLVMDialect::getDataLayoutAttrName();
  llvm::LLVMContext llctx;
  std::unique_ptr<llvm::Module> mod;
  std::unique_ptr<llvm::TargetMachine> tm;
  if (emitsLLVM) {
    timer.begin(timings ? &timings->runtime_load : nullptr);
    auto buffer = llvm::MemoryBuffer::getMemBuffer(
        llvm::StringRef(runtimeBitcode, runtimeLen), "tsllvm_rt.bc",
        /*RequiresNullTerminator=*/false);
    auto runtime =
        separateRuntime
            ? llvm::getOwningLazyBitcodeModule(std::move(buffer), llctx)
            : llvm::parseBitcodeFile(buffer->getMemBufferRef(), llctx);
    if (!runtime)
      return fail(error, "invalid runtime bitcode: " +
                             llvm::toString(runtime.takeError()));
    mod = std::move(*runtime);
    const auto &triple = mod->getTargetTriple();
    const auto &layout = mod->getDataLayout();
    if (triple.str().empty() ||
        (opts.target &&
         triple.normalize() != llvm::Triple::normalize(opts.target)))
      return fail(error, "runtime target mismatch: expected " +
                             std::string(opts.target ? opts.target
                                                     : "a target triple") +
                             ", found " + triple.str());
    if (auto msg = makeTargetMachine(opts, *mod, tm); !msg.empty())
      return fail(error, msg);
    if (layout.isDefault() || !tm->isCompatibleDataLayout(layout))
      return fail(error, "runtime data layout mismatch for " + triple.str() +
                             ": expected " +
                             tm->createDataLayout().getStringRepresentation() +
                             ", found " + layout.getStringRepresentation());

    auto stamp = [&](llvm::StringRef attr, llvm::StringRef value) {
      auto expected = mlir::StringAttr::get(&ctx, value);
      if (auto existing = (*module)->getAttr(attr);
          existing && existing != expected)
        return false;
      (*module)->setAttr(attr, expected);
      return true;
    };
    if (!stamp(tripleAttr, triple.str()) ||
        !stamp(layoutAttr, layout.getStringRepresentation()))
      return fail(error,
                  "input MLIR target attributes disagree with the runtime");
  } else if (opts.target && !(*module)->hasAttr(tripleAttr)) {
    (*module)->setAttr(tripleAttr, mlir::StringAttr::get(&ctx, opts.target));
  }

  timer.begin(timings ? &timings->mlir_passes : nullptr);
  {
    mlir::PassManager pm(&ctx);
    if (opts.pipeline) {
      auto pipeline = mlir::parsePassPipeline(opts.pipeline, diagStream);
      if (mlir::failed(pipeline))
        return fail(error, "invalid --pipeline:\n" + diags);
      if (pipeline->getOpAnchorName() != "builtin.module")
        return fail(error, "--pipeline must be rooted at builtin.module");
      static_cast<mlir::OpPassManager &>(pm) = std::move(*pipeline);
      if (emitsLLVM)
        pm.addInstrumentation(std::make_unique<CustomPipelineProviderDemand>(
            *module, primitiveLocaleDemand));
      // The driver's value encoding is not part of the pipeline text.
      std::string loweringOptions = opts.flags & TsllvmJscEncoding
                                        ? "value-encoding=jsc"
                                        : "value-encoding=nanbox";
      if (opts.flags & TsllvmCheckLlvmFacts)
        loweringOptions += " check-llvm-facts=true";
      for (mlir::Pass &pass : pm.getPasses())
        if (pass.getArgument() == "tsllvm-lower-to-llvm" &&
            mlir::failed(pass.initializeOptions(loweringOptions,
                                                [&](const llvm::Twine &msg) {
                                                  diagStream << msg << '\n';
                                                  return mlir::failure();
                                                })))
          return fail(error, "invalid --pipeline:\n" + diags);
    } else {
      // Remove disconnected catch and finally blocks before promoting local
      // slots.
      pm.addPass(mlir::createCanonicalizerPass());
      pm.addPass(tsllvm::createSplitSuspensions());
      pm.addPass(tsllvm::createLocalizeEntrySlots());
      pm.addPass(mlir::createMem2Reg());
      pm.addPass(mlir::createCanonicalizerPass());
      pm.addPass(mlir::createCSEPass());
      if (emitsLLVM)
        pm.addPass(std::make_unique<LinkProviderDemandPass>(
            primitiveLocaleDemand, regexpRequired, closedWorld));
      tsllvm::DynToLLVMOptions lowering;
      lowering.valueEncoding = opts.flags & TsllvmJscEncoding
                                   ? tsllvm::ValueEncoding::Jsc
                                   : tsllvm::ValueEncoding::NanBox;
      lowering.stableOwnData = !(opts.flags & TsllvmDisableStableOwnData);
      lowering.checkLlvmFacts = opts.flags & TsllvmCheckLlvmFacts;
      pm.addPass(tsllvm::createDynToLLVM(lowering));
    }
    if (opts.flags & (TsllvmDebugLineTables | TsllvmDebugFull))
      addDebugScopes(pm, *module, opts);
    if (mlir::failed(mlir::applyPassManagerCLOptions(pm)))
      return fail(error, "invalid MLIR pass manager options:\n" + diags);
    auto timer = std::make_unique<mlir::DefaultTimingManager>();
    mlir::applyDefaultTimingManagerCLOptions(*timer);
    if (opts.flags & TsllvmTimePasses)
      timer->setEnabled(true);
    pm.enableTiming(std::move(timer));
    if (opts.flags & TsllvmPrintPasses) {
      llvm::errs() << "MLIR pipeline: ";
      pm.printAsTextualPipeline(llvm::errs());
      llvm::errs() << '\n';
    }
    if (mlir::failed(pm.run(*module)))
      return fail(error, "lowering failed:\n" + diags);
  }

  auto incomplete = module->walk([](mlir::Operation *op) {
    return llvm::isa<mlir::ModuleOp>(op) ||
                   llvm::isa<mlir::LLVM::LLVMDialect>(op->getDialect())
               ? mlir::WalkResult::advance()
               : mlir::WalkResult::interrupt();
  });
  if (incomplete.wasInterrupted())
    return fail(error, "MLIR pipeline did not lower all operations to LLVM");

  if (opts.loweredMLIR) {
    stage(opts, "emit LLVM dialect MLIR");
    auto msg = writeArtifact(opts.loweredMLIR, [&](llvm::raw_fd_ostream &out) {
      (*module)->print(out, mlir::OpPrintingFlags().enableDebugInfo());
      out << '\n';
      return std::string();
    });
    if (!msg.empty())
      return fail(error, msg);
  }
  timer.finish();
  if (!emitsLLVM)
    return 0;

  stage(opts, "translate LLVM IR");
  timer.begin(timings ? &timings->llvm_translate : nullptr);
  if (opts.flags & (TsllvmDebugLineTables | TsllvmDebugFull))
    locateSyntheticCalls(*module);
  auto program = mlir::translateModuleToLLVMIR(*module, llctx, "program");
  if (!program)
    return fail(error, "translation to LLVM IR failed:\n" + diags);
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
  llvm::StringRef targetCPU = tm->getTargetCPU();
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
        llctx,
        llvm::ArrayRef<uint8_t>(realmBindings.data(), realmBindings.size()));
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
    if (llvm::Linker::linkModules(*mod, std::move(*provider)))
      return llvm::createStringError("could not link bitcode");
    return llvm::Error::success();
  };
  if (!separateRuntime && simdutfLen &&
      (linkFeatures & (TSLLVM_LINK_WEB_TEXT | TSLLVM_LINK_WEB_TEXT_DECODER))) {
    if (auto err =
            linkProvider(simdutfBitcode, simdutfLen, "tsllvm_simdutf.bc"))
      return fail(error, "linking the text provider failed: " +
                             llvm::toString(std::move(err)));
  }
  if (linkDecimal) {
    if (auto err =
            linkProvider(decimalBitcode, decimalLen, "tsllvm_decimal.bc"))
      return fail(error, "linking the decimal parser failed: " +
                             llvm::toString(std::move(err)));
  }
  const bool library = opts.flags & TsllvmLibrary;
  if (opts.flags & TsllvmFlushNativeStdio) {
    // Constructors in explicitly linked native inputs can buffer stdio
    // output before main. Publish it before the first direct console write.
    auto *main = mod->getFunction(library ? "tsjs_main" : "main");
    auto *flush = mod->getFunction("tsllvm_rt_flush_native_stdio");
    if (!main || main->isDeclaration() || !flush)
      return fail(error, "missing runtime entry points for native stdio");
    llvm::IRBuilder<> entry(&main->getEntryBlock().front());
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
  if (opts.flags & (TsllvmDebugLineTables | TsllvmDebugFull))
    anchorRuntimeEntryDebugInfo(*mod);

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
  optimize(*mod, *tm, opts);
  if (requirements) {
    *requirements |= programIntlRequirements(*mod);
    const auto *compiler = mod->getFunction("tsllvm_regexp_compile_linked");
    if (compiler && !compiler->hasExternalWeakLinkage() &&
        !compiler->use_empty())
      *requirements |= TsllvmLink_regexp_compiler;
  }
  timer.begin(timings ? &timings->codegen : nullptr);

  if (opts.llvmIR) {
    stage(opts, "emit LLVM IR");
    auto msg = writeArtifact(opts.llvmIR, [&](llvm::raw_fd_ostream &out) {
      mod->print(out, nullptr);
      return std::string();
    });
    if (!msg.empty())
      return fail(error, msg);
  }
  if (opts.bitcode) {
    stage(opts, "emit LLVM bitcode");
    auto msg = writeArtifact(opts.bitcode, [&](llvm::raw_fd_ostream &out) {
      llvm::WriteBitcodeToFile(*mod, out);
      return std::string();
    });
    if (!msg.empty())
      return fail(error, msg);
  }
  // Unrestricted outlining can increase both link size and hot-path latency.
  // On targets that leave it off, restrict -Oz outlining to known cold code.
  llvm::cl::Option *sizeOutliner = nullptr;
  if (opts.optLevel == 5 && (opts.assembly || opts.object) &&
      tm->Options.EnableMachineOutliner &&
      !tm->Options.SupportsDefaultOutlining) {
    auto *flag =
        llvm::cl::getRegisteredOptions().lookup("enable-machine-outliner");
    if (flag && flag->getNumOccurrences() == 0) {
      if (flag->addOccurrence(0, "enable-machine-outliner", "conservative-pgo"))
        return fail(error, "cannot enable the LLVM machine outliner");
      sizeOutliner = flag;
    }
  }
  llvm::scope_exit restoreOutliner([&] {
    if (sizeOutliner)
      sizeOutliner->reset();
  });
  if (opts.assembly) {
    stage(opts, "emit assembly");
    // Native codegen mutates the module. Emit each format from the same IR.
    auto copy = opts.object ? llvm::CloneModule(*mod) : nullptr;
    auto msg = emitNative(copy ? *copy : *mod, *tm, opts.assembly,
                          llvm::CodeGenFileType::AssemblyFile);
    if (!msg.empty())
      return fail(error, msg);
  }
  if (opts.object) {
    stage(opts, "emit object");
    auto msg =
        emitNative(*mod, *tm, opts.object, llvm::CodeGenFileType::ObjectFile);
    if (!msg.empty())
      return fail(error, msg);
  }
  timer.finish();
  return 0;
}
