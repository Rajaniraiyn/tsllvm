#include "BackendPipeline.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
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
#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"
#include "tsllvm/InitAll.h"
#include "tsllvm_builtin_module_ids.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_layout.h"
#include "tsllvm_source_records.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace tsllvm::backend {
namespace {

// The reachability analyses share helpers and feed LinkDemand.
// clang-format off
#include "DebugInfo.inc"
#include "ProgramReachability.inc"
#include "RegExpReachability.inc"
#include "DateLocaleReachability.inc"
#include "IntlReachability.inc"
#include "PrimitiveLocaleReachability.inc"
#include "LinkDemand.inc"
// clang-format on

// Off-switch for native stack limit checks (-Xllvm -tsllvm-stack-guards=0).
llvm::cl::opt<bool> stackGuards("tsllvm-stack-guards", llvm::cl::init(true),
                                llvm::cl::Hidden);

} // namespace

int compileProgram(llvm::StringRef mlirText, const RuntimeBitcode &bitcode,
                   const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer,
                   TsllvmPhaseTimings *timings, uint32_t *requirements,
                   char **error) {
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
  auto module =
      mlir::parseSourceString<mlir::ModuleOp>(mlirText, &ctx, "program.mlir");
  if (!module)
    return fail(error, "invalid MLIR from the front end:\n" + diags);

  timer.finish();
  const bool emitsLLVM =
      opts.llvmIR || opts.bitcode || opts.assembly || opts.object;
  const bool closedWorld =
      !opts.pipeline &&
      !(opts.flags & (TsllvmKeepBuiltins | TsllvmFlushNativeStdio));
  const auto temporal = emitsLLVM
                            ? collectTemporalLinkDemand(*module, closedWorld)
                            : TemporalLinkDemand{};
  if (temporal.named && !bitcode.temporal.size)
    return fail(error,
                std::string("Temporal requires provider bitcode for target ") +
                    (opts.target ? opts.target : "host"));
  const bool linkTemporal = temporal.required && bitcode.temporal.size;
  // A precompiled runtime build links the runtime variant that carries the
  // native Temporal provider.
  const bool separateRuntime = opts.flags & TsllvmSeparateRuntime;
  bool regexpRequired = true;
  const bool pruneRuntime = emitsLLVM && !separateRuntime && closedWorld;
  if (emitsLLVM && decimalPolicy == DecimalPolicy::FastFloat &&
      (separateRuntime || !bitcode.decimal.size))
    return fail(error, "fast-float requires host runtime bitcode");
  auto initialDemand = collectInitialLinkDemand(
      *module, pruneRuntime, pruneRuntime && opts.optLevel, closedWorld,
      emitsLLVM, emitsLLVM && (opts.flags & TsllvmVerbose));
  initialDemand.bindings[TSLLVM_REALM_Temporal] = linkTemporal;
  initialDemand.features = (initialDemand.features & ~TSLLVM_LINK_TEMPORAL) |
                           (linkTemporal ? TSLLVM_LINK_TEMPORAL : 0);
  if (linkTemporal) {
    initialDemand.features |= temporal.types;
    if (temporal.types & TSLLVM_LINK_TEMPORAL_INSTANT)
      initialDemand.features |= TSLLVM_LINK_BIGINT;
  }
  PrimitiveLocaleDemand primitiveLocaleDemand;
  if (requirements) {
    *requirements = initialDemand.normalization ? TsllvmLink_normalization : 0;
    if (separateRuntime)
      *requirements |= TsllvmLink_precompiled_runtime |
                       (linkTemporal ? TsllvmLink_temporal_runtime : 0);
  }

  const auto tripleAttr = mlir::LLVM::LLVMDialect::getTargetTripleAttrName();
  const auto layoutAttr = mlir::LLVM::LLVMDialect::getDataLayoutAttrName();
  llvm::LLVMContext llctx;
  std::unique_ptr<llvm::Module> mod;
  std::unique_ptr<llvm::TargetMachine> tm;
  if (emitsLLVM) {
    timer.begin(timings ? &timings->runtime_load : nullptr);
    const auto &runtime = bitcode.runtime;
    if (auto msg =
            loadRuntime(opts, llvm::StringRef(runtime.data, runtime.size),
                        separateRuntime, llctx, mod, tm);
        !msg.empty())
      return fail(error, msg);
    const auto &triple = mod->getTargetTriple();
    const auto &layout = mod->getDataLayout();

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
      if (stackGuards)
        pm.addPass(tsllvm::createInsertStackGuards());
      if (emitsLLVM)
        pm.addPass(std::make_unique<LinkProviderDemandPass>(
            primitiveLocaleDemand, regexpRequired, closedWorld));
      tsllvm::DynToLLVMOptions lowering;
      lowering.valueEncoding = opts.flags & TsllvmJscEncoding
                                   ? tsllvm::ValueEncoding::Jsc
                                   : tsllvm::ValueEncoding::NanBox;
      if (const char *census = std::getenv("TSLLVM_HEAP_CENSUS"))
        lowering.heapCensus = llvm::StringRef(census) == "1";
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
    auto msg = emitLoweredMLIR(*module, opts);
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
  return compileLLVM(std::move(program), mod, *tm, bitcode, initialDemand,
                     primitiveLocaleDemand, regexpRequired, separateRuntime,
                     opts, timer, timings, requirements, error);
}

} // namespace tsllvm::backend
