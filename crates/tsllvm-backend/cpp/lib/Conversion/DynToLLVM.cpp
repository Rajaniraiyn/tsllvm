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
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/ADT/TypeSwitch.h"
#include "llvm/IR/DataLayout.h"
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
#define GEN_PASS_DEF_LOCALIZEENTRYSLOTS
#define GEN_PASS_DEF_SPLITSUSPENSIONS
#include "tsllvm/Conversion/Passes.h.inc"
} // namespace tsllvm

namespace tsllvm::lowering {

// Analyses and rewrites on the dyn module that run before conversion.
#include "BindingFields.inc"
#include "EntrySlots.inc"

#include "BindingSlots.inc"
#include "CellEscape.inc"
#include "ClosedCallInputs.inc"
#include "PrivateSlotTbaa.inc"
#include "SlotControlFlow.inc"
#include "SlotFacts.inc"

#include "CaptureCopies.inc"
#include "Int32Loops.inc"
#include "KnownClosureTargets.inc"
#include "NativeCallSignatures.inc"
#include "NativeStorage.inc"
#include "PrivateObjectFields.inc"
#include "PrivatePackedArrays.inc"

#include "ScalarBindings.inc"

#include "SplitSuspensions.inc"

bool Runtime::numberOperand(Operation *op, unsigned operand) const {
  return bindingFacts.get(op, operand).is(ValueFacts::Kind::Number);
}

bool Runtime::hasStringOperand(Operation *op) const {
  return bindingFacts.hasStringOperand(op);
}

bool Runtime::hasNumberKey(Operation *op) const {
  return bindingFacts.hasNumberKey(op);
}

bool Runtime::hasLiteralKey(Operation *op) const {
  return bindingFacts.hasLiteralKey(op);
}

// Lowering patterns, one area per file.
#include "ExceptionLowering.inc"
#include "ScalarLowering.inc"
#include "ValueLowering.inc"

#include "BinaryOperatorLowering.inc"
#include "GuardLowering.inc"

#include "ConsoleLowering.inc"
#include "MathLowering.inc"

#include "IntrinsicLowering.inc"

#include "ThrowSiteLowering.inc"

#include "BigIntLowering.inc"
#include "BinaryLowering.inc"
#include "BindingLowering.inc"
#include "ClassLowering.inc"
#include "ClosureLowering.inc"
#include "FfiLowering.inc"
#include "NativeStorageLowering.inc"
#include "ObjectLowering.inc"

#include "CommonJSLowering.inc"
#include "StableOwnData.inc"

#include "FrameLayoutLowering.inc"

#include "AsyncLowering.inc"
#include "DisposalLowering.inc"
#include "HeapSafepoints.inc"
#include "IteratorLowering.inc"
#include "ModuleEvaluationLowering.inc"
#include "ProcessLowering.inc"
#include "SuspensionLowering.inc"
#include "Test262Lowering.inc"

#include "ArrayLowering.inc"
#include "IntlDateLowering.inc"
#include "IntlDisplayLowering.inc"
#include "IntlListLowering.inc"
#include "IntlLocaleLowering.inc"
#include "IntlLowering.inc"
#include "IntlNumberLowering.inc"
#include "IntlPluralLowering.inc"
#include "IntlProviderCalls.inc"
#include "IntlRelativeLowering.inc"
#include "IntlSegmenterLowering.inc"
#include "RegExpLowering.inc"
#include "StackLowering.inc"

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
      Int32Loops(rt.bindingFacts).rewrite(module);
    }
    module.walk([](func::FuncOp fn) {
      fn->removeAttr(ClosedFunctionAttr);
      for (unsigned i = 0; i < fn.getNumArguments(); ++i)
        fn.removeArgAttr(i, OrdinaryArgumentAttr);
    });
    if (stableOwnData.getValue())
      reuseStableOwnData(module);
    if (directClosureCalls.getValue()) {
      SymbolTable symbols(module);
      module.walk([&](dyn::InvokeOp invoke) {
        if (auto entry = knownClosureEntry(invoke.getCallee(), symbols))
          rt.knownClosureCalls.try_emplace(invoke, entry);
      });
    }
    insertEntryHeapPolls(module);
    weightColdBranches(module, rt.options.exceptionBranchWeights,
                       rt.options.coldPathWeights &&
                           !rt.options.forceIntrinsicMiss);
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

    if (failed(applyFullConversion(module, target, std::move(patterns))))
      signalPassFailure();
  }
};

} // namespace
} // namespace tsllvm::lowering
