#ifndef TSLLVM_DIALECT_DYN_DYNDIALECT_TD
#define TSLLVM_DIALECT_DYN_DYNDIALECT_TD

include "mlir/IR/OpBase.td"

def Dyn_Dialect : Dialect {
  let name = "dyn";
  let summary = "Language-neutral dynamic value dialect";
  let description = [{
    The `dyn` dialect models boxed dynamic-language values and the operations
    on them. Every operation keeps the full semantics of its source language,
    including coercion order and side effects. Lowering to unboxed
    representations happens only where analysis or guards prove it is valid.
  }];
  let cppNamespace = "::tsllvm::dyn";
  let useDefaultTypePrinterParser = 1;
  let useDefaultAttributePrinterParser = 1;
  let hasConstantMaterializer = 1;
  let dependentDialects = ["::mlir::arith::ArithDialect"];
  // Front-end facts the conversion consumes and then removes.
  // `dyn.closed`: a non-private func.func whose callers and closures the
  // conversion may treat as all visible, like a private one.
  // `dyn.ordinary`: a func.func argument that never holds a TDZ hole or an
  // exception marker.
  // `dyn.resumable_entry`: the suspension splitter's native resume entry.
  let discardableAttrs = (ins
    "::mlir::UnitAttr":$closed,
    "::mlir::UnitAttr":$ordinary,
    "::mlir::UnitAttr":$resumable_entry
  );
}

class Dyn_Op<string mnemonic, list<Trait> traits = []>
    : Op<Dyn_Dialect, mnemonic, traits>;

#endif // TSLLVM_DIALECT_DYN_DYNDIALECT_TD
