// Shared state and helpers for the dyn-to-LLVM lowering patterns, and the
// entry points of each lowering area.

#ifndef TSLLVM_CONVERSION_LOWERINGRUNTIME_H
#define TSLLVM_CONVERSION_LOWERINGRUNTIME_H

#include "IntlProviderABI.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"
#include "tsllvm_layout.h"

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Interfaces/FunctionInterfaces.h"
#include "mlir/Transforms/DialectConversion.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"

#include <cassert>
#include <climits>
#include <type_traits>

namespace tsllvm::lowering {

using namespace mlir;

/// Lowering choices, fixed before any pattern runs.
struct LoweringOptions {
  bool useJscEncoding = false;
  bool guardArrayMethods = true;
  bool coldPathWeights = true;
  bool elideArrayGuards = false;
  bool forceIntrinsicMiss = false;
  bool exceptionBranchWeights = true;
  bool inlineArgumentLoads = true;
  bool inlineInvoke = true;
  bool wideBitwise = true;
  bool literalPropertyCache = true;
  bool heapCensus = false;
};

/// Operand facts the slot analysis records before lowering (SlotFacts.inc).
struct LoweringFacts;

/// Shared state for patterns: runtime declarations and interned strings.
struct Runtime {
  Runtime(ModuleOp module, const LoweringOptions &options,
          LoweringFacts &bindingFacts)
      : module(module), options(options), bindingFacts(bindingFacts) {}

  ModuleOp module;
  const LoweringOptions options;
  bool groupedConsole = false;
  struct StringGlobals {
    LLVM::GlobalOp bytes;
    LLVM::GlobalOp cache;
  };
  llvm::StringMap<StringGlobals> strings;
  unsigned counter = 0;
  LoweringFacts &bindingFacts;
  llvm::DenseSet<Value> privateSlots;
  llvm::DenseMap<Operation *, FlatSymbolRefAttr> knownClosureCalls;
  llvm::DenseMap<Operation *, unsigned> censusClasses;
  llvm::DenseSet<Operation *> heapGeneratorInvokes;

  // Queries over `bindingFacts`, defined beside the analysis.
  bool numberOperand(Operation *op, unsigned operand) const;
  bool hasStringOperand(Operation *op) const;
  bool hasNumberKey(Operation *op) const;
  StringAttr literalKey(Operation *op) const;

  uint64_t immediate(tsv_immediate kind) const {
    return (options.useJscEncoding ? TSV_JSC_SPECIAL : TSV_NANBOX_SPECIAL) +
           kind;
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

  LLVM::LLVMFuncOp declare(OpBuilder &b, StringRef name);

  Value call(OpBuilder &b, Location loc, StringRef name, ValueRange args) {
    auto fn = declare(b, name);
    auto call = LLVM::CallOp::create(b, loc, fn, args);
    if (isa<LLVM::LLVMVoidType>(fn.getFunctionType().getReturnType()))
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

  Value literalReadCache(OpBuilder &b, Location loc) {
    LLVM::GlobalOp global;
    {
      OpBuilder::InsertionGuard guard(b);
      b.setInsertionPointToStart(module.getBody());
      auto type = LLVM::LLVMArrayType::get(i64(), sizeof(tsliteral_read_cache) /
                                                      sizeof(uint64_t));
      global = LLVM::GlobalOp::create(
          b, module.getLoc(), type, /*isConstant=*/false,
          LLVM::Linkage::Private,
          (Twine("tsjs.cache.") + Twine(counter++)).str(), Attribute{},
          alignof(tsliteral_read_cache));
      Block *initializer = b.createBlock(&global.getInitializerRegion());
      b.setInsertionPointToStart(initializer);
      Value zero = LLVM::ZeroOp::create(b, loc, type);
      LLVM::ReturnOp::create(b, loc, ValueRange{zero});
    }
    return LLVM::AddressOfOp::create(b, loc, global);
  }

  Value stringStorage(OpBuilder &b, Location loc, StringRef bytes) {
    auto &global = strings[bytes].cache;
    if (!global)
      global = newCacheSlot(b, TSLLVM_RAW_CACHE_PREFIX);
    return LLVM::AddressOfOp::create(b, loc, global);
  }

  Value stringValue(OpBuilder &b, Location loc, StringRef bytes,
                    bool nativeRef = false) {
    Value cache = stringStorage(b, loc, bytes);
    Value data = bytesPtr(b, loc, bytes);
    Value len = constI64(b, loc, bytes.size());
    return nativeRef
               ? call(b, loc, "tsllvm_rt_string_ref_lit", {cache, data, len})
               : call(b, loc, "tsllvm_rt_string_lit", {cache, data, len});
  }
};

template <typename OpTy> struct RtPattern : OpConversionPattern<OpTy> {
  RtPattern(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt)
      : OpConversionPattern<OpTy>(tc, ctx), rt(rt) {}
  Runtime &rt;
};

inline DenseI32ArrayAttr exceptionWeights(MLIRContext *ctx) {
  return DenseI32ArrayAttr::get(ctx, {1, 2000});
}

using BinaryKind = dyn::BinaryKind;

/// Bitwise operators, whose Number forms have a wide runtime entry.
bool numberBitwise(BinaryKind kind);

// Immutable environments and resume layouts use ABI words carrying native
// bits. The type comes from the layout instead of a JavaScript value tag.
Value nativeSlotBits(OpBuilder &builder, Location loc, Value value,
                     Runtime &rt);
Value fromNativeSlotBits(OpBuilder &builder, Location loc, Value bits,
                         Type type);

//===----------------------------------------------------------------------===//
// Native runtime ABI
//===----------------------------------------------------------------------===//

// Derive MLIR ABI types from the declarations checked by the C compiler.
template <typename T> Type layoutType(Runtime &rt) {
  if constexpr (std::is_void_v<T>)
    return rt.voidTy();
  else if constexpr (std::is_pointer_v<T>)
    return rt.ptr();
  else if constexpr (std::is_same_v<T, double>)
    return Float64Type::get(rt.module.getContext());
  else {
    static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
    return IntegerType::get(rt.module.getContext(), sizeof(T) * CHAR_BIT);
  }
}

template <typename Result, typename... Args>
LLVM::LLVMFuncOp declareLayout(Runtime &rt, OpBuilder &b, StringRef name,
                               Result (*)(Args...)) {
  SmallVector<Type, sizeof...(Args)> types{layoutType<Args>(rt)...};
  return rt.declare(b, name, layoutType<Result>(rt), types);
}

inline void appendRuntimeAttribute(Runtime &rt, OpBuilder &builder,
                                   Location loc, SmallVectorImpl<Value> &args,
                                   uint64_t value) {
  args.push_back(rt.constI64(builder, loc, value));
}

inline void appendRuntimeAttribute(Runtime &rt, OpBuilder &builder,
                                   Location loc, SmallVectorImpl<Value> &args,
                                   StringRef value) {
  args.push_back(rt.bytesPtr(builder, loc, value));
  args.push_back(rt.constI64(builder, loc, value.size()));
}

struct RuntimeCallProvider {
  StringRef symbol;
  LLVM::LLVMFuncOp (*declare)(Runtime &, OpBuilder &, StringRef);
};

template <typename Signature>
constexpr RuntimeCallProvider runtimeCallProvider(StringRef symbol) {
  return {symbol, [](Runtime &rt, OpBuilder &builder, StringRef name) {
            return declareLayout(rt, builder, name,
                                 static_cast<Signature>(nullptr));
          }};
}

// A native provider whose LLVM signature comes from its C declaration, so the
// C++ compiler checks the ABI the lowering passes. Only the function's type is
// used: the providers are linked into compiled programs, not into the
// compiler, so the compiler must never take their address (Mach-O ld rejects
// the undefined references that ELF builds happen to drop).
#define TSLLVM_PROVIDER(function)                                              \
  runtimeCallProvider<decltype(&function)>(#function)
#define TSLLVM_DECLARE_PROVIDER(rt, builder, function)                         \
  declareLayout(rt, builder, #function,                                        \
                static_cast<decltype(&function)>(nullptr))

template <typename Op> struct RuntimePatternConfig;

#include "RuntimePatterns.inc"

// Follow the result aliases of ordinary own definitions. Publishing the
// receiver, joining it through a block argument, or any unmodelled use leaves
// the site in the cycle-candidate class.
inline unsigned censusPlacement(Value allocation) {
  if (allocation.use_empty())
    return 1;
  SmallVector<Value> aliases{allocation};
  while (!aliases.empty()) {
    for (OpOperand &use : aliases.pop_back_val().getUses()) {
      auto define = dyn_cast<dyn::ObjectDefineOp>(use.getOwner());
      if (use.getOperandNumber() != 0 || !define || define.getMode() ||
          !define.getKey().getDefiningOp<dyn::StringOp>())
        return 7;
      aliases.push_back(define.getResult());
    }
  }
  return 5;
}

// Lower operations whose operands already match the native ABI. Prepend
// fixed provider addresses or append an attribute when the call requires it.
template <typename Op> struct RuntimeCallLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;
  using Config = RuntimePatternConfig<Op>;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args;
    for (const auto &provider : Config::providers()) {
      auto function = provider.declare(rt, rw, provider.symbol);
      args.push_back(LLVM::AddressOfOp::create(rw, loc, function));
    }
    auto operands = adaptor.getOperands();
    args.append(operands.begin(), operands.end());
    if constexpr (Config::attribute != nullptr)
      appendRuntimeAttribute(rt, rw, loc, args, (op.*Config::attribute)());

    unsigned results = op->getNumResults();
    assert(results <= 1 && "expected at most one native result");
    Value value = rt.call(rw, loc, Config::entry, args);
    if constexpr (std::is_same_v<Op, dyn::ObjectNewOp> ||
                  std::is_same_v<Op, dyn::ArrayNewOp>) {
      if (rt.options.heapCensus) {
        std::string label = op->getName().getStringRef().str();
        if (auto source = loc->findInstanceOf<FileLineColLoc>())
          label = (llvm::Twine(source.getFilename().getValue()) + ":" +
                   llvm::Twine(source.getLine()) + ":" +
                   llvm::Twine(source.getColumn()) + " " + label)
                      .str();
        auto report = rt.declare(rw, "tsllvm_rt_heap_census_label", rt.voidTy(),
                                 {rt.i64(), rt.ptr(), rt.i32()});
        unsigned placement = rt.censusClasses.lookup(op.getOperation());
        LLVM::CallOp::create(
            rw, loc, report,
            ValueRange{value, rt.bytesPtr(rw, loc, label),
                       rt.constI32(rw, loc, placement ? placement : 7)});
      }
    }
    if (results)
      rw.replaceOp(op, value);
    else
      rw.eraseOp(op);
    return success();
  }
};

//===----------------------------------------------------------------------===//
// Rewrites on the dyn module that run before dialect conversion
//===----------------------------------------------------------------------===//

/// Whether a self-contained entry may skip Array method guards.
bool canElideArrayGuards(ModuleOp module);
/// Fold constant console calls and record whether output can be grouped.
void prepareConsoleCalls(Runtime &rt, bool fold);
/// Weight exception edges and guards as cold.
void weightColdBranches(ModuleOp module, bool exceptions, bool guards);
/// Reuse data snapshots proven stable across their uses.
void reuseStableOwnData(ModuleOp module);

//===----------------------------------------------------------------------===//
// Patterns, one function per lowering area
//===----------------------------------------------------------------------===//

// Values, operators and exceptions.
void populateValuePatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateBinaryOperatorPatterns(const TypeConverter &converter,
                                    RewritePatternSet &patterns, Runtime &rt);
void populateGuardPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateScalarPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt);
void populateExceptionPatterns(const TypeConverter &converter,
                               RewritePatternSet &patterns, Runtime &rt);
void populateThrowSitePatterns(const TypeConverter &converter,
                               RewritePatternSet &patterns, Runtime &rt);
void populateConsolePatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt);
void populateIntrinsicPatterns(const TypeConverter &converter,
                               RewritePatternSet &patterns, Runtime &rt);
void populateBigIntPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt);

// Objects, closures and calls.
void populateClosurePatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt);
void populateObjectPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt);
void populateClassPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateBindingPatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt);
void populateNativeStoragePatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt);
void populateArrayPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateBinaryPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt);
void populateCommonJSPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt);
void populateStableOwnDataPatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt);
void populateFfiPatterns(const TypeConverter &converter,
                         RewritePatternSet &patterns, Runtime &rt);
void populateRegExpPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt);

// Suspension, modules and the process.
void populateSuspensionPatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt);
void populateAsyncPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateIteratorPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt);
void populateDisposalPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt);
void populateHeapSafepointPatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt);
void populateModuleEvaluationPatterns(const TypeConverter &converter,
                                      RewritePatternSet &patterns, Runtime &rt);
void populateProcessPatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt);
void populateStackPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt);
void populateTest262Patterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt);

// Intl.
void populateIntlPatterns(const TypeConverter &converter,
                          RewritePatternSet &patterns, Runtime &rt);
void populateIntlProviderPatterns(const TypeConverter &converter,
                                  RewritePatternSet &patterns, Runtime &rt);
void populateIntlDatePatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt);
void populateIntlDisplayPatterns(const TypeConverter &converter,
                                 RewritePatternSet &patterns, Runtime &rt);
void populateIntlListPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt);
void populateIntlLocalePatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt);
void populateIntlNumberPatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt);
void populateIntlPluralPatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt);
void populateIntlRelativePatterns(const TypeConverter &converter,
                                  RewritePatternSet &patterns, Runtime &rt);
void populateIntlSegmenterPatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt);

} // namespace tsllvm::lowering

#endif // TSLLVM_CONVERSION_LOWERINGRUNTIME_H
