#ifndef TSLLVM_CONVERSION_PASSES_H
#define TSLLVM_CONVERSION_PASSES_H

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"

namespace tsllvm {

#define GEN_PASS_DECL
#include "tsllvm/Conversion/Passes.h.inc"

// Driver-supplied encoding for a conversion pass constructed by the pipeline
// parser. The conversion consumes the attribute before LLVM translation.
inline constexpr char ValueEncodingAttr[] = "dyn.use_jsc_encoding";

std::unique_ptr<mlir::Pass> createDynToLLVM(bool useJscEncoding,
                                            bool enableStableOwnData);

std::unique_ptr<mlir::Pass> createSplitSuspensions();
std::unique_ptr<mlir::Pass> createLocalizeEntrySlots();

#define GEN_PASS_REGISTRATION
#include "tsllvm/Conversion/Passes.h.inc"

} // namespace tsllvm

#endif // TSLLVM_CONVERSION_PASSES_H
