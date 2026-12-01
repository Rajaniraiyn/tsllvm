// Lowering of the dyn dialect (plus func/cf/arith) to the LLVM dialect.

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

using namespace mlir;
namespace dyn = tsllvm::dyn;

namespace {

std::string globalSlotName(StringRef name) {
  return (TSLLVM_GLOBAL_SLOT_PREFIX + name).str();
}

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

/// Shared state for patterns: runtime declarations and interned strings.
struct Runtime {
  ModuleOp module;
  bool useJscEncoding;
  bool groupedConsole = false;
  bool guardArrayMethods = true;
  bool elideArrayGuards = false;
  bool forceIntrinsicMiss = false;
  bool inlineArgumentLoads = true;
  bool inlineInvoke = true;
  bool wideBitwise = true;
  bool literalPropertyCache = true;
  struct StringGlobals {
    LLVM::GlobalOp bytes;
    LLVM::GlobalOp cache;
  };
  llvm::StringMap<StringGlobals> strings;
  unsigned counter = 0;
  LoweringFacts bindingFacts;
  llvm::DenseSet<Value> privateSlots;
  llvm::DenseMap<Operation *, FlatSymbolRefAttr> knownClosureCalls;

  uint64_t immediate(tsv_immediate kind) const {
    return (useJscEncoding ? TSV_JSC_SPECIAL : TSV_NANBOX_SPECIAL) + kind;
  }

  Type i64() { return IntegerType::get(module.getContext(), 64); }
  Type i32() { return IntegerType::get(module.getContext(), 32); }
  Type ptr() { return LLVM::LLVMPointerType::get(module.getContext()); }
  Type voidTy() { return LLVM::LLVMVoidType::get(module.getContext()); }

  LLVM::LLVMFuncOp declare(OpBuilder &b, StringRef name, Type result,
                           ArrayRef<Type> args) {
    if (auto fn = module.lookupSymbol<LLVM::LLVMFuncOp>(name))
      return fn;
    OpBuilder::InsertionGuard guard(b);
    b.setInsertionPointToStart(module.getBody());
    return LLVM::LLVMFuncOp::create(b, module.getLoc(), name,
                                    LLVM::LLVMFunctionType::get(result, args));
  }

  Value call(OpBuilder &b, Location loc, StringRef name, Type result,
             ValueRange args) {
    SmallVector<Type> types(args.getTypes());
    auto fn = declare(b, name, result, types);
    auto call = LLVM::CallOp::create(b, loc, fn, args);
    if (isa<LLVM::LLVMVoidType>(result))
      return {};
    return call.getResult();
  }

  Value constI64(OpBuilder &b, Location loc, uint64_t v) {
    return LLVM::ConstantOp::create(
        b, loc, i64(), b.getI64IntegerAttr(static_cast<int64_t>(v)));
  }

  Value constI32(OpBuilder &b, Location loc, int32_t v) {
    return LLVM::ConstantOp::create(b, loc, i32(), b.getI32IntegerAttr(v));
  }

  // A fixed-size buffer per site and activation. Placing the alloca at the
  // use would grow the stack on every loop iteration at -O0.
  Value stackArgs(OpBuilder &b, Operation *op, ValueRange args) {
    Location loc = op->getLoc();
    if (args.empty())
      return LLVM::ZeroOp::create(b, loc, ptr());
    auto parent = op->getParentOfType<FunctionOpInterface>();
    if (!parent)
      return {};
    Value data;
    {
      OpBuilder::InsertionGuard guard(b);
      b.setInsertionPointToStart(&parent.getFunctionBody().front());
      Value size = constI64(b, loc, args.size());
      data = LLVM::AllocaOp::create(b, loc, ptr(), i64(), size, 8);
    }
    for (auto [i, arg] : llvm::enumerate(args)) {
      Value index = constI64(b, loc, i);
      Value slot =
          LLVM::GEPOp::create(b, loc, ptr(), i64(), data, ValueRange{index});
      LLVM::StoreOp::create(b, loc, arg, slot);
    }
    return data;
  }

  /// Pointer to a private, NUL-terminated constant holding `bytes`.
  Value bytesPtr(OpBuilder &b, Location loc, StringRef bytes) {
    LLVM::GlobalOp &global = strings[bytes].bytes;
    if (!global) {
      OpBuilder::InsertionGuard guard(b);
      b.setInsertionPointToStart(module.getBody());
      std::string data = bytes.str();
      data.push_back('\0');
      auto ty = LLVM::LLVMArrayType::get(
          IntegerType::get(module.getContext(), 8), data.size());
      global = LLVM::GlobalOp::create(
          b, module.getLoc(), ty, /*isConstant=*/true, LLVM::Linkage::Private,
          ("tsjs.str." + Twine(counter++)).str(), b.getStringAttr(data),
          /*alignment=*/1);
    }
    return LLVM::AddressOfOp::create(b, loc, global);
  }

  /// A fresh zero-initialized private i64 global.
  LLVM::GlobalOp newCacheSlot(OpBuilder &b, StringRef prefix) {
    OpBuilder::InsertionGuard guard(b);
    b.setInsertionPointToStart(module.getBody());
    return LLVM::GlobalOp::create(
        b, module.getLoc(), i64(), /*isConstant=*/false, LLVM::Linkage::Private,
        (prefix + Twine(counter++)).str(), b.getI64IntegerAttr(0),
        /*alignment=*/8);
  }

  Value cacheSlot(OpBuilder &b, Location loc,
                  StringRef prefix = "tsjs.cache.") {
    return LLVM::AddressOfOp::create(b, loc, newCacheSlot(b, prefix));
  }

  Value stringValue(OpBuilder &b, Location loc, StringRef bytes,
                    bool nativeRef = false) {
    auto &global = strings[bytes].cache;
    if (!global)
      global = newCacheSlot(b, TSLLVM_RAW_CACHE_PREFIX);
    Value cache = LLVM::AddressOfOp::create(b, loc, global);
    Value data = bytesPtr(b, loc, bytes);
    Value len = constI64(b, loc, bytes.size());
    return nativeRef ? call(b, loc, "tsllvm_rt_string_ref_lit", ptr(),
                            {cache, data, len})
                     : call(b, loc, "tsllvm_rt_string_lit", i64(),
                            {cache, data, len});
  }
};

#include "LayoutLowering.inc"

template <typename OpTy> struct RtPattern : OpConversionPattern<OpTy> {
  RtPattern(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt)
      : OpConversionPattern<OpTy>(tc, ctx), rt(rt) {}
  Runtime &rt;
};

template <typename OpTy, tsv_immediate Kind>
struct ConstLowering : RtPattern<OpTy> {
  using RtPattern<OpTy>::RtPattern;
  LogicalResult matchAndRewrite(OpTy op, typename OpTy::Adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op,
                 this->rt.constI64(rw, op.getLoc(), this->rt.immediate(Kind)));
    return success();
  }
};

struct BoolLowering : RtPattern<dyn::BoolOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BoolOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.constI64(rw, op.getLoc(),
                                 rt.immediate(op.getValue() ? TSV_IMM_TRUE
                                                            : TSV_IMM_FALSE)));
    return success();
  }
};

struct NumberLowering : RtPattern<dyn::NumberOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::NumberOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    llvm::APFloat v = op.getValueAttr().getValue();
    uint64_t bits =
        v.isNaN() ? TSV_CANONICAL_NAN : v.bitcastToAPInt().getZExtValue();
    uint64_t offset = rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
    rw.replaceOp(
        op, rt.constI64(rw, op.getLoc(), tsv_encode_double_bits(bits, offset)));
    return success();
  }
};

struct StringLowering : RtPattern<dyn::StringOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::StringOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.stringValue(rw, op.getLoc(), op.getValue()));
    return success();
  }
};

#include "ScalarLowering.inc"

#include "GuardLowering.inc"

#include "BinaryOperatorLowering.inc"

struct UnaryLowering : RtPattern<dyn::UnaryOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::UnaryOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    std::string fn =
        ("tsllvm_rt_unary_" + dyn::stringifyUnaryKind(op.getKind())).str();
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), fn, rt.i64(), {adaptor.getOperand()}));
    return success();
  }
};

struct TruthyLowering : RtPattern<dyn::TruthyOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::TruthyOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value r =
        rt.call(rw, loc, "tsllvm_rt_truthy", rt.i32(), {adaptor.getValue()});
    Value zero =
        LLVM::ConstantOp::create(rw, loc, rt.i32(), rw.getI32IntegerAttr(0));
    rw.replaceOp(
        op, LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, r, zero));
    return success();
  }
};

struct IsNullishLowering : RtPattern<dyn::IsNullishOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::IsNullishOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value isNull = LLVM::ICmpOp::create(
        rw, loc, LLVM::ICmpPredicate::eq, adaptor.getValue(),
        rt.constI64(rw, loc, rt.immediate(TSV_IMM_NULL)));
    Value isUndefined = LLVM::ICmpOp::create(
        rw, loc, LLVM::ICmpPredicate::eq, adaptor.getValue(),
        rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)));
    rw.replaceOp(op, LLVM::OrOp::create(rw, loc, isNull, isUndefined));
    return success();
  }
};

struct LocalLowering : RtPattern<dyn::LocalOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::LocalOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value one = rt.constI64(rw, loc, 1);
    Value slot = LLVM::AllocaOp::create(
        rw, loc, rt.ptr(), layoutType<tscell>(rt), one, alignof(tscell));
    LLVM::StoreOp::create(
        rw, loc, rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)), slot);
    rw.replaceOp(op, slot);
    return success();
  }
};

struct GlobalLowering : RtPattern<dyn::GlobalOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::GlobalOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    LLVM::GlobalOp::create(
        rw, op.getLoc(), layoutType<tscell>(rt), /*isConstant=*/false,
        LLVM::Linkage::Internal, globalSlotName(op.getSymName()),
        rw.getI64IntegerAttr(static_cast<int64_t>(
            rt.immediate(op.getLexical() ? TSV_IMM_HOLE : TSV_IMM_UNDEFINED))),
        alignof(tscell));
    rw.eraseOp(op);
    return success();
  }
};

struct GlobalRefLowering : RtPattern<dyn::GlobalRefOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::GlobalRefOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto sym =
        FlatSymbolRefAttr::get(rw.getContext(), globalSlotName(op.getName()));
    rw.replaceOp(op, LLVM::AddressOfOp::create(rw, op.getLoc(), rt.ptr(), sym));
    return success();
  }
};

struct LoadLowering : RtPattern<dyn::LoadOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::LoadOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto load = LLVM::LoadOp::create(rw, op.getLoc(), layoutType<tscell>(rt),
                                     adaptor.getRef());
    if (rt.privateSlots.contains(op.getRef()))
      load.setTbaaAttr(privateSlotTbaa(rw));
    rw.replaceOp(op, load);
    return success();
  }
};

struct StoreLowering : RtPattern<dyn::StoreOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::StoreOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto store = LLVM::StoreOp::create(rw, op.getLoc(), adaptor.getValue(),
                                       adaptor.getRef());
    if (rt.privateSlots.contains(op.getRef()))
      store.setTbaaAttr(privateSlotTbaa(rw));
    rw.eraseOp(op);
    return success();
  }
};

struct CheckInitLowering : RtPattern<dyn::CheckInitOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CheckInitOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto messageAttr = op->getAttrOfType<StringAttr>("message");
    std::string message = messageAttr ? messageAttr.getValue().str()
                                      : "Cannot access '" + op.getName().str() +
                                            "' before initialization";
    Value bytes = rt.bytesPtr(rw, loc, message);
    Value len = rt.constI64(rw, loc, message.size());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_check_init", rt.i64(),
                             {adaptor.getValue(), bytes, len}));
    return success();
  }
};

#include "ConsoleLowering.inc"
#include "MathLowering.inc"

#include "IntrinsicLowering.inc"

struct ThrowErrorLowering : RtPattern<dyn::ThrowErrorOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ThrowErrorOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef kindName = dyn::stringifyErrorKind(op.getKind());
    Value kind = rt.bytesPtr(rw, loc, kindName);
    Value klen = rt.constI64(rw, loc, kindName.size());
    Value msg = rt.bytesPtr(rw, loc, op.getMessage());
    Value mlen = rt.constI64(rw, loc, op.getMessage().size());
    rt.call(rw, loc, "tsllvm_rt_throw_error", rt.voidTy(),
            {kind, klen, msg, mlen});
    rw.eraseOp(op);
    return success();
  }
};

struct RaiseLowering : RtPattern<dyn::RaiseOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RaiseOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_raise", rt.voidTy(),
            {adaptor.getValue()});
    rw.eraseOp(op);
    return success();
  }
};

struct TakeExceptionLowering : RtPattern<dyn::TakeExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::TakeExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_take_exception", rt.i64(), {}));
    return success();
  }
};

struct IsExceptionLowering : RtPattern<dyn::IsExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::IsExceptionOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value token = rt.constI64(rw, loc, rt.immediate(TSV_IMM_EXCEPTION));
    rw.replaceOp(op, LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq,
                                          adaptor.getValue(), token));
    return success();
  }
};

struct ReturnExceptionLowering : RtPattern<dyn::ReturnExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ReturnExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Value token = rt.constI64(rw, op.getLoc(), rt.immediate(TSV_IMM_EXCEPTION));
    rw.replaceOpWithNewOp<LLVM::ReturnOp>(op, ValueRange{token});
    return success();
  }
};

struct ReportExceptionLowering : RtPattern<dyn::ReportExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ReportExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto name = op.getEsmStartup() ? "tsllvm_rt_report_esm_exception"
                                   : "tsllvm_rt_report_exception";
    auto report = rt.declare(rw, name, rt.voidTy(), {});
    report.setNoreturnAttr(rw.getUnitAttr());
    report.setColdAttr(rw.getUnitAttr());
    LLVM::CallOp::create(rw, op.getLoc(), report, ValueRange{});
    rw.replaceOpWithNewOp<LLVM::UnreachableOp>(op);
    return success();
  }
};

#include "RuntimeCallLowering.inc"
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
#include "SplitSuspensions.inc"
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
#include "IntlRelativeLowering.inc"
#include "IntlSegmenterLowering.inc"
#include "RegExpLowering.inc"
#include "StackLowering.inc"

struct DynToLLVMPass : tsllvm::impl::DynToLLVMBase<DynToLLVMPass> {
  explicit DynToLLVMPass(bool useJscEncoding = false,
                         bool enableStableOwnData = true)
      : useJscEncoding(useJscEncoding) {
    stableOwnData = enableStableOwnData;
  }
  explicit DynToLLVMPass(const tsllvm::DynToLLVMOptions &options)
      : DynToLLVMBase(options) {}

  void runOnOperation() override {
    ModuleOp module = getOperation();
    if (failed(splitSuspensions(module))) {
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

    bool useJsc = useJscEncoding;
    if (auto attr =
            module->getAttrOfType<BoolAttr>(tsllvm::ValueEncodingAttr)) {
      useJsc = attr.getValue();
      module->removeAttr(tsllvm::ValueEncodingAttr);
    }
    Runtime rt{module, useJsc};
    rt.guardArrayMethods = guardArrayMethods.getValue();
    rt.elideArrayGuards = rt.guardArrayMethods && canElideArrayGuards(module);
    rt.forceIntrinsicMiss = forceIntrinsicMiss.getValue();
    rt.inlineArgumentLoads = inlineArgumentLoads.getValue();
    rt.inlineInvoke = inlineInvoke.getValue();
    rt.wideBitwise = wideBitwise.getValue();
    rt.literalPropertyCache = literalPropertyCache.getValue();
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
      auto nativeCalls =
          specializeNativeCallArguments(ctx, callers, rt.bindingFacts);
      // Native ABI rewrites preserve reference uses and reaching writes.
      // BindingSlots and BindingFields read the current operands of each write.
      if (!nativeCalls.empty()) {
        if (failed(rt.bindingFacts.analyze(module, *slots, controlFlow))) {
          signalPassFailure();
          return;
        }
      }
      if (specializeNativeCallResults(ctx, callers, rt.bindingFacts,
                                      nativeCalls)) {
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
      ScalarBindings(ctx, rt.bindingFacts, storage, rt.wideBitwise,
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
    RewritePatternSet patterns(ctx);
    populateFuncToLLVMConversionPatterns(converter, patterns);
    cf::populateControlFlowToLLVMConversionPatterns(converter, patterns);
    arith::populateArithToLLVMConversionPatterns(converter, patterns);
    patterns.add<
        ConstLowering<dyn::UndefinedOp, TSV_IMM_UNDEFINED>,
        ConstLowering<dyn::NullOp, TSV_IMM_NULL>,
        ConstLowering<dyn::HoleOp, TSV_IMM_HOLE>, BoolLowering, NumberLowering,
        StringLowering, BinaryLowering, TypeHintLowering, UnaryLowering,
        TruthyLowering, IsNullishLowering, LocalLowering, GlobalLowering,
        GlobalRefLowering, LoadLowering, StoreLowering, CheckInitLowering,
        PrintLowering, PrintArgsLowering, ThrowErrorLowering, RaiseLowering,
        RaiseAtLowering, ExceptionSiteLowering, ResumeRaiseLowering,
        TakeExceptionLowering, ReturnExceptionLowering, IsExceptionLowering,
        ReportExceptionLowering, CellLowering, ClosureLowering, CaptureLowering,
        CallLowering<dyn::CallOp>, CallLowering<dyn::InvokeOp>,
        CallLowering<dyn::ConstructOp>, ArgLowering>(converter, ctx, rt);
    patterns
        .add<NumberPairLowering, NumberSubLowering, UnboxScalarLowering,
             BoxScalarLowering, NumberToInt32Lowering, StringRefLiteralLowering,
             StringRefPredicateLowering<dyn::StringRefTruthyOp>,
             StringRefPredicateLowering<dyn::StringRefEqualOp>>(converter, ctx,
                                                                rt);
    patterns.add<BigIntLowering>(converter, ctx, rt);
    patterns.add<FfiOpenLowering>(converter, ctx, rt);
    patterns.add<BinaryFloat64SpanLowering,
                 BinaryFloat64AccessLowering<dyn::BinaryFloat64LoadOp>,
                 BinaryFloat64AccessLowering<dyn::BinaryFloat64StoreOp>>(
        converter, ctx, rt);
    addObjectLowering(patterns, converter, ctx, rt);
    addCommonJSLowering(patterns, converter, ctx, rt);
    patterns.add<StableOwnDataLowering>(converter, ctx, rt);
    addIteratorLowering(patterns, converter, ctx, rt);
    addDisposalLowering(patterns, converter, ctx, rt);
    addSuspensionLowering(patterns, converter, ctx, rt);
    patterns.add<HeapPollLowering>(converter, ctx, rt);
    addAsyncLowering(patterns, converter, ctx, rt);
    patterns.add<ProcessEntryLowering>(converter, ctx, rt);
    addModuleEvaluationLowering(patterns, converter, ctx, rt);
    patterns.add<Test262InstallLowering, Test262ScriptLowering,
                 Test262LexicalRefLowering>(converter, ctx, rt);
    addClassLowering(patterns, converter, ctx, rt);
    patterns.add<ConsoleStatusLowering>(converter, ctx, rt);
    patterns.add<BindingPresentLowering, CopyDataPropertiesLowering,
                 ArgumentsNewLowering, ArgumentsMapLowering, NativeCellLowering,
                 NativeLoadLowering, NativeStoreLowering>(converter, ctx, rt);
    addArrayLowering(patterns, converter, ctx, rt);
    patterns.add<IntrinsicLowering<dyn::IntrinsicPristineOp>,
                 IntrinsicLowering<dyn::RealmGlobalOp>,
                 IntrinsicLowering<dyn::RealmGetOp>,
                 IntrinsicLowering<dyn::BuiltinLinkOp>,
                 IntrinsicLowering<dyn::BuiltinGetOp>,
                 IntrinsicLowering<dyn::IntrinsicValueOp>,
                 IntrinsicLowering<dyn::IntrinsicCallOp>,
                 IntrinsicLowering<dyn::SloppyReceiverOp>>(converter, ctx, rt);
    addIntlRuntimeCalls(patterns, converter, ctx, rt);
    patterns
        .add<IntlCanonicalizeLocalesLowering, IntlCanonicalizerValueLowering,
             IntlNumberEnUSLowering, IntlResolveLocaleLowering,
             IntlSupportedLocalesLowering, IntlNumberAtLocaleLowering,
             IntlCollatorEnUSLowering, IntlCollatorAtLocaleLowering,
             IntlCollatorOptionsLowering, IntlCollatorValueLowering,
             IntlLocaleCompareLookupLowering, IntlLocaleCompareInvokeLowering,
             IntlDatePrepareLowering, IntlDateAtLocaleLowering,
             IntlDateZoneLowering, IntlDateEnUSLowering,
             IntlDateMethodEnUSLowering, IntlDateMethodAtLocaleLowering,
             IntlPluralEnUSLowering, IntlRelativeEnUSLowering,
             IntlLocaleToStringLowering, IntlLocalePropertyLowering,
             IntlLocaleTransformLowering, IntlSegmentContainingLowering,
             IntlSegmentConfigureLowering, IntlSegmentAtLocaleLowering,
             IntlSegmenterValueLowering, IntlListEnUSLowering,
             IntlListResolveLocaleLowering, IntlListAtLocaleLowering,
             IntlListValueLowering, IntlDisplayNameEnUSLowering>(converter, ctx,
                                                                 rt);
    patterns.add<IntlDisplayValueLowering, IntlDisplayConfigureLowering,
                 IntlDisplayAtLocaleLowering>(converter, ctx, rt);
    patterns.add<IntlLocaleValueLowering, IntlLocaleValuesLowering>(converter,
                                                                    ctx, rt);
    addRegExpLowering(patterns, converter, ctx, rt);
    patterns.add<IntlRelativeConfigureLowering, IntlRelativeAtLocaleLowering,
                 IntlRelativeValueLowering>(converter, ctx, rt);
    patterns.add<IntlNumberConfigureLowering, IntlNumberConfiguredLowering,
                 IntlNumberRangeLowering, IntlNumberValueLowering>(converter,
                                                                   ctx, rt);
    patterns.add<IntlPluralConfigureLowering, IntlPluralAtLocaleLowering,
                 IntlPluralRangeLowering, IntlPluralValueLowering>(converter,
                                                                   ctx, rt);
    patterns.add<IntlLocaleConfigureLowering, IntlLocaleInfoLowering>(converter,
                                                                      ctx, rt);
    patterns.add<IntlDateConfigureLowering, IntlDateConfiguredLowering,
                 IntlDateMethodOptionsLowering, IntlDateRangeLowering,
                 IntlDateValueLowering>(converter, ctx, rt);
    patterns.add<StackSiteLowering, StackFormatFrameLowering>(converter, ctx,
                                                              rt);

    if (failed(applyFullConversion(module, target, std::move(patterns))))
      signalPassFailure();
  }

private:
  bool useJscEncoding = false;
};

} // namespace

std::unique_ptr<Pass> tsllvm::createDynToLLVM(bool useJscEncoding,
                                              bool enableStableOwnData) {
  return std::make_unique<DynToLLVMPass>(useJscEncoding, enableStableOwnData);
}

std::unique_ptr<Pass> tsllvm::createSplitSuspensions() {
  return std::make_unique<SplitSuspensionsPass>();
}

std::unique_ptr<Pass> tsllvm::createLocalizeEntrySlots() {
  return std::make_unique<LocalizeEntrySlotsPass>();
}
