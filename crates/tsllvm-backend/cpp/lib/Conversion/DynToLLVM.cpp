// Lowering of the dyn dialect (plus func/cf/arith) to the LLVM dialect.

#include "LoweringRuntime.h"

#include "IntlProviderABI.h"
#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"
#include "tsllvm/Dialect/Dyn/PrimitiveConstant.h"
#include "tsllvm_builtin_module_ids.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_layout.h"
#include "tsllvm_source_records.h"

#include "mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h"
#include "mlir/Analysis/DataFlow/DeadCodeAnalysis.h"
#include "mlir/Analysis/DataLayoutAnalysis.h"
#include "mlir/Analysis/Liveness.h"
#include "mlir/Conversion/ArithToLLVM/ArithToLLVM.h"
#include "mlir/Conversion/ControlFlowToLLVM/ControlFlowToLLVM.h"
#include "mlir/Conversion/FuncToLLVM/ConvertFuncToLLVM.h"
#include "mlir/Conversion/LLVMCommon/ConversionTarget.h"
#include "mlir/Conversion/LLVMCommon/TypeConverter.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/Dominance.h"
#include "mlir/IR/Matchers.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/ControlFlowInterfaces.h"
#include "mlir/Interfaces/FunctionInterfaces.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/ADT/TypeSwitch.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Error.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/TargetParser/Triple.h"

#include "mlir/Transforms/DialectConversion.h"
#include "mlir/Transforms/Mem2Reg.h"
#include "llvm/ADT/StringMap.h"
#include <climits>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <memory>

namespace tsllvm {
#define GEN_PASS_DEF_DYNTOLLVM
#include "tsllvm/Conversion/Passes.h.inc"
} // namespace tsllvm

namespace tsllvm::lowering {

// Prototype for #962: measure a per-site guard miss counter.
static llvm::cl::opt<unsigned> guardMissLimit(
    "tsllvm-guard-miss-limit", llvm::cl::init(0),
    llvm::cl::desc("Send a Number guard site to its generic path after this "
                   "many misses (0 disables the counter)"));

// Analyses and rewrites on the dyn module that run before conversion.
#include "BindingFields.inc"

#include "BindingSlots.inc"
#include "CellEscape.inc"
#include "ClosedCallInputs.inc"
#include "HeapSafepointAnalysis.inc"
#include "SlotControlFlow.inc"
#include "SlotFacts.inc"

#include "CaptureCopies.inc"
#include "Int32Loops.inc"
#include "KnownClosureTargets.inc"
#include "NativeCallSignatures.inc"
#include "NativeStorage.inc"
#include "NativeStringChecks.inc"
#include "PrivateObjectFields.inc"
#include "PrivatePackedArrays.inc"

#include "ScalarBindings.inc"

// Conversion has no lowering for an unsplit activation. Name the missing pass
// rather than report an illegal operation.
static LogicalResult verifySuspensionsSplit(ModuleOp module) {
  auto unsplit = module.walk([](Operation *op) {
    if (!isa<dyn::GeneratorStartOp, dyn::AsyncStartOp,
             dyn::AsyncGeneratorStartOp, dyn::SuspendOp, dyn::AwaitOp>(op))
      return WalkResult::advance();
    op->emitOpError("requires tsllvm-split-suspensions earlier in the "
                    "pipeline");
    return WalkResult::interrupt();
  });
  return failure(unsplit.wasInterrupted());
}

bool Runtime::numberOperand(Operation *op, unsigned operand) const {
  return bindingFacts.get(op, operand).is(ValueFacts::Kind::Number);
}

bool Runtime::hasStringOperand(Operation *op) const {
  return bindingFacts.hasStringOperand(op);
}

bool Runtime::hasNumberKey(Operation *op) const {
  return bindingFacts.hasNumberKey(op);
}

StringAttr Runtime::literalKey(Operation *op) const {
  return bindingFacts.literalKey(op);
}

// Lowering patterns live in DynToLLVM{Values,Objects,Control,Intl}.cpp.

namespace {

struct DynToLLVMPass : tsllvm::impl::DynToLLVMBase<DynToLLVMPass> {
  using DynToLLVMBase::DynToLLVMBase;

  void runOnOperation() override {
    ModuleOp module = getOperation();
    if (failed(verifySuspensionsSplit(module))) {
      signalPassFailure();
      return;
    }
    MLIRContext *ctx = &getContext();

    LLVMTypeConverter converter(ctx);
    converter.addConversion([](dyn::ValueType t) -> Type {
      return IntegerType::get(t.getContext(), 64);
    });
    converter.addConversion([](dyn::RefType t) -> Type {
      return LLVM::LLVMPointerType::get(t.getContext());
    });

    converter.addConversion([](dyn::ArgsType t) -> Type {
      return LLVM::LLVMPointerType::get(t.getContext());
    });
    converter.addConversion([](dyn::StackPCType t) -> Type {
      return LLVM::LLVMPointerType::get(t.getContext());
    });
    converter.addConversion([](dyn::StackFrameType t) -> Type {
      return LLVM::LLVMPointerType::get(t.getContext());
    });

    LLVMConversionTarget target(*ctx);
    target.addLegalOp<ModuleOp>();

    LoweringOptions options;
    options.useJscEncoding = valueEncoding == tsllvm::ValueEncoding::Jsc;
    options.guardArrayMethods = guardArrayMethods;
    options.coldPathWeights = coldPathWeights;
    options.elideArrayGuards =
        options.guardArrayMethods && canElideArrayGuards(module);
    options.forceIntrinsicMiss = forceIntrinsicMiss;
    options.exceptionBranchWeights = exceptionBranchWeights;
    options.inlineArgumentLoads = inlineArgumentLoads;
    options.inlineInvoke = inlineInvoke;
    options.wideBitwise = wideBitwise;
    options.literalPropertyCache = literalPropertyCache;
    options.heapCensus = heapCensus;
    LoweringFacts bindingFacts;
    Runtime rt(module, options, bindingFacts);
    prepareConsoleCalls(rt, foldConsole.getValue());
    if (useSlotFacts.getValue()) {
      if (privateObjectFields.getValue())
        scalarizePrivateObjectFields(
            module, getAnalysis<DataLayoutAnalysis>().getAtOrAbove(module));
      fuseCellInitialization(module);
      applyCellEscapeFacts(module, rt.privateSlots);
      std::optional<BindingSlots> slots(std::in_place, module);
      std::optional<SlotControlFlow> controlFlow;
      if (closedCallFacts.getValue())
        rt.bindingFacts.setCallInputs(module);
      if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
        signalPassFailure();
        return;
      }
      if (CaptureCopies(module, *slots, rt.bindingFacts).rewrite()) {
        slots.emplace(module);
        if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
          signalPassFailure();
          return;
        }
      }
      auto callers = collectPrivateCallers(module);
      auto stringABI = nativeCallContracts.getValue() ? nativeStringABI(module)
                                                      : std::nullopt;
      auto nativeCalls = specializeNativeCallArguments(
          ctx, callers, rt.bindingFacts, nativeCallContracts.getValue(),
          stringABI);
      // Native ABI rewrites preserve reference uses and reaching writes.
      // BindingSlots and BindingFields read the current operands of each write.
      if (!nativeCalls.empty()) {
        if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
          signalPassFailure();
          return;
        }
      }
      if (specializeNativeCallResults(
              ctx, callers, rt.bindingFacts, nativeCalls,
              nativeCallContracts.getValue(), stringABI)) {
        if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
          signalPassFailure();
          return;
        }
      }
      if (privatePackedArrays.getValue()) {
        auto changed = scalarizePrivatePackedArrays(
            module, *slots, rt.bindingFacts, controlFlow, nativeCalls);
        if (failed(changed)) {
          signalPassFailure();
          return;
        }
        if (*changed) {
          slots.emplace(module);
          // Eliminating the literal's exception tests can change live edges.
          controlFlow.reset();
          if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
            signalPassFailure();
            return;
          }
        }
      }
      NativeStorage storage(module, *slots, rt.bindingFacts);
      ScalarBindings(ctx, rt.bindingFacts, storage, rt.options.wideBitwise,
                     nativeIndexedAccess.getValue())
          .rewrite(module, nativeCalls, nativeWordReuse.getValue());
      Int32Loops(rt.bindingFacts, int32LoopMultiply.getValue()).rewrite(module);
    }
    if (stableOwnData.getValue())
      reuseStableOwnData(module);
    if (directClosureCalls.getValue()) {
      SymbolTable symbols(module);
      module.walk([&](dyn::InvokeOp invoke) {
        if (auto entry = knownClosureEntry(invoke.getCallee(), symbols))
          rt.knownClosureCalls.try_emplace(invoke, entry);
      });
    }
    insertHeapPolls(rt);
    module.walk([](func::FuncOp fn) {
      fn->removeAttr(ClosedFunctionAttr);
      fn->removeAttr(ResumableEntryAttr);
      for (unsigned i = 0; i < fn.getNumArguments(); ++i)
        fn.removeArgAttr(i, OrdinaryArgumentAttr);
    });
    weightColdBranches(module, rt.options.exceptionBranchWeights,
                       rt.options.coldPathWeights &&
                           !rt.options.forceIntrinsicMiss);
    countGuardMisses(rt, guardMissLimit.getValue());
    if (options.heapCensus)
      module.walk([&](Operation *op) {
        if (isa<dyn::ObjectNewOp, dyn::ArrayNewOp>(op))
          rt.censusClasses.insert({op, censusPlacement(op->getResult(0))});
      });

    RewritePatternSet patterns(ctx);
    populateFuncToLLVMConversionPatterns(converter, patterns);
    cf::populateControlFlowToLLVMConversionPatterns(converter, patterns);
    arith::populateArithToLLVMConversionPatterns(converter, patterns);
    populateValuePatterns(converter, patterns, rt);
    populateBinaryOperatorPatterns(converter, patterns, rt);
    populateGuardPatterns(converter, patterns, rt);
    populateConsolePatterns(converter, patterns, rt);
    populateExceptionPatterns(converter, patterns, rt);
    populateThrowSitePatterns(converter, patterns, rt);
    populateClosurePatterns(converter, patterns, rt);
    populateScalarPatterns(converter, patterns, rt);
    populateBigIntPatterns(converter, patterns, rt);
    populateFfiPatterns(converter, patterns, rt);
    populateBinaryPatterns(converter, patterns, rt);
    populateObjectPatterns(converter, patterns, rt);
    populateCommonJSPatterns(converter, patterns, rt);
    populateStableOwnDataPatterns(converter, patterns, rt);
    populateIteratorPatterns(converter, patterns, rt);
    populateDisposalPatterns(converter, patterns, rt);
    populateSuspensionPatterns(converter, patterns, rt);
    populateHeapSafepointPatterns(converter, patterns, rt);
    populateAsyncPatterns(converter, patterns, rt);
    populateProcessPatterns(converter, patterns, rt);
    populateModuleEvaluationPatterns(converter, patterns, rt);
    populateTest262Patterns(converter, patterns, rt);
    populateClassPatterns(converter, patterns, rt);
    populateBindingPatterns(converter, patterns, rt);
    populateNativeStoragePatterns(converter, patterns, rt);
    populateArrayPatterns(converter, patterns, rt);
    populateIntrinsicPatterns(converter, patterns, rt);
    populateIntlPatterns(converter, patterns, rt);
    populateIntlProviderPatterns(converter, patterns, rt);
    populateIntlSegmenterPatterns(converter, patterns, rt);
    populateIntlListPatterns(converter, patterns, rt);
    populateIntlDisplayPatterns(converter, patterns, rt);
    populateIntlLocalePatterns(converter, patterns, rt);
    populateRegExpPatterns(converter, patterns, rt);
    populateIntlRelativePatterns(converter, patterns, rt);
    populateIntlNumberPatterns(converter, patterns, rt);
    populateIntlPluralPatterns(converter, patterns, rt);
    populateIntlDatePatterns(converter, patterns, rt);
    populateStackPatterns(converter, patterns, rt);

    if (failed(applyFullConversion(module, target, std::move(patterns)))) {
      signalPassFailure();
      return;
    }
    if (checkLlvmFacts.getValue() && nativeCallContracts.getValue())
      checkNativeStringContracts(module);
  }
};

} // namespace
} // namespace tsllvm::lowering
