#ifndef TSLLVM_DIALECT_DYN_DYNOPS_TD
#define TSLLVM_DIALECT_DYN_DYNOPS_TD

include "mlir/IR/SymbolInterfaces.td"
include "mlir/Interfaces/MemorySlotInterfaces.td"
include "mlir/Interfaces/SideEffectInterfaces.td"
include "tsllvm/Dialect/Dyn/DynAttrs.td"
include "tsllvm/Dialect/Dyn/DynDialect.td"
include "tsllvm/Dialect/Dyn/DynTypes.td"

def Dyn_BindingResource : Resource<"::tsllvm::dyn::BindingResource">;
def Dyn_IOResource : Resource<"::tsllvm::dyn::IOResource">;
def Dyn_IOWrite : MemWrite<Dyn_IOResource>;

//===----------------------------------------------------------------------===//
// Constants
//===----------------------------------------------------------------------===//

class Dyn_ConstOp<string mnemonic> : Dyn_Op<mnemonic, [Pure, ConstantLike]> {
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
  let hasFolder = 1;
}

def Dyn_UndefinedOp : Dyn_ConstOp<"undefined"> { let summary = "undefined"; }
def Dyn_NullOp : Dyn_ConstOp<"null"> { let summary = "null"; }
def Dyn_HoleOp : Dyn_ConstOp<"hole"> {
  let summary = "Internal marker for a TDZ binding or absent class heritage";
  let hasVerifier = 1;
}

def Dyn_BoolOp : Dyn_Op<"bool", [Pure, ConstantLike]> {
  let summary = "A boolean constant";
  let arguments = (ins BoolAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
  let hasFolder = 1;
}

def Dyn_NumberOp : Dyn_Op<"number", [Pure, ConstantLike]> {
  let summary = "An IEEE-754 double constant";
  let arguments = (ins F64Attr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
  let hasFolder = 1;
}

def Dyn_StringOp : Dyn_Op<"string", [Pure, ConstantLike]> {
  let summary = "A string constant";
  let description = [{
    `value` holds the string as WTF-8 so that lone surrogates survive. The
    runtime materializes it once per site as a UTF-16 string.
  }];
  let arguments = (ins StrAttr:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
  let hasFolder = 1;
}

//===----------------------------------------------------------------------===//
// Operators
//===----------------------------------------------------------------------===//

def Dyn_BinaryOp : Dyn_Op<"binary"> {
  let summary = "A binary operator with full source-language semantics";
  // Coercions can run user code, so memory effects are unknown.
  let arguments = (ins Dyn_BinaryKindAttr:$kind, Dyn_ValueType:$lhs,
                       Dyn_ValueType:$rhs);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$kind $lhs `,` $rhs attr-dict";
  let hasFolder = 1;
}

def Dyn_TypeHintOp : Dyn_Op<"type_hint", [Pure]> {
  let summary = "Identity carrying a source type prediction";
  let arguments = (ins Dyn_ValueType:$value, Dyn_HintAttr:$hint);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_UnaryOp : Dyn_Op<"unary"> {
  let summary = "A unary operator with full source-language semantics";
  // Coercions can run user code, so memory effects are unknown.
  let arguments = (ins Dyn_UnaryKindAttr:$kind, Dyn_ValueType:$operand);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$kind $operand attr-dict";
  let hasFolder = 1;
}

def Dyn_TruthyOp : Dyn_Op<"truthy", [Pure]> {
  let summary = "ToBoolean";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
  let hasFolder = 1;
}

def Dyn_IsNullishOp : Dyn_Op<"is_nullish", [Pure]> {
  let summary = "Test whether a value is null or undefined";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
  let hasFolder = 1;
}

//===----------------------------------------------------------------------===//
// Bindings
//===----------------------------------------------------------------------===//

def Dyn_LocalOp : Dyn_Op<"local", [DeclareOpInterfaceMethods<PromotableAllocationOpInterface>]> {
  let summary = "A function-local binding slot";
  let description = [{
    The slot starts with `undefined`. The frontend explicitly initializes
    lexical bindings with `dyn.hole` to mark their temporal dead zone.
  }];
  let results = (outs Res<Dyn_RefType, "", [MemAlloc<Dyn_BindingResource>]>:$ref);
  let assemblyFormat = "attr-dict";
}

def Dyn_GlobalOp : Dyn_Op<"global", [Symbol]> {
  let summary = "A script or module binding slot";
  let description = [{ An optional lexical marker starts the slot in its TDZ. }];
  let arguments = (ins SymbolNameAttr:$sym_name, UnitAttr:$lexical);
  let assemblyFormat = "$sym_name attr-dict";
}

def Dyn_GlobalRefOp : Dyn_Op<"global_ref", [Pure, DeclareOpInterfaceMethods<SymbolUserOpInterface>]> {
  let summary = "Address of a script-scope binding";
  let arguments = (ins FlatSymbolRefAttr:$name);
  let results = (outs Dyn_RefType:$ref);
  let assemblyFormat = "$name attr-dict";
}

def Dyn_LoadOp : Dyn_Op<"load", [DeclareOpInterfaceMethods<PromotableMemOpInterface>]> {
  let summary = "Read a binding";
  let arguments = (ins Arg<Dyn_RefType, "", [MemRead<Dyn_BindingResource>]>:$ref);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$ref attr-dict";
}

def Dyn_StoreOp : Dyn_Op<"store", [DeclareOpInterfaceMethods<PromotableMemOpInterface>]> {
  let summary = "Write a binding";
  let arguments = (ins Dyn_ValueType:$value,
                       Arg<Dyn_RefType, "", [MemWrite<Dyn_BindingResource>]>:$ref,
                       OptionalAttr<Dyn_HintAttr>:$hint);
  let assemblyFormat = "$value `,` $ref attr-dict";
}

def Dyn_CheckInitOp : Dyn_Op<"check_init"> {
  let summary = "Throw ReferenceError if a lexical binding is in its TDZ";
  let arguments = (ins Dyn_ValueType:$value, StrAttr:$name,
                       OptionalAttr<StrAttr>:$message);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value `,` $name attr-dict";
}

//===----------------------------------------------------------------------===//
// Effects
//===----------------------------------------------------------------------===//

def Dyn_PrintOp : Dyn_Op<"print"> {
  let summary = "Native console operation with Node.js util.format semantics";
  let arguments = (ins Variadic<Dyn_ValueType>:$args,
                       OptionalAttr<Dyn_ConsoleMethodAttr>:$method);
  // Parenthesized so that a zero-argument print can't swallow the next line.
  let assemblyFormat = "`(` $args `)` attr-dict";
}

def Dyn_PrintArgsOp : Dyn_Op<"print_args"> {
  let summary = "Invoke a native console function with a borrowed argument vector";
  let arguments = (ins Dyn_ArgsType:$args, I64:$count,
                       OptionalAttr<Dyn_ConsoleMethodAttr>:$method);
  let assemblyFormat = "$args `,` $count attr-dict";
}

def Dyn_ConsoleStatusOp : Dyn_Op<"console.status"> {
  let summary = "Return the completion status of a console operation";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_ThrowErrorOp : Dyn_Op<"throw_error"> {
  let summary = "Set a new built-in error as the pending exception";
  let arguments = (ins Dyn_ErrorKindAttr:$kind, StrAttr:$message);
  let assemblyFormat = "$kind `,` $message attr-dict";
}

def Dyn_RaiseOp : Dyn_Op<"raise"> {
  let summary = "Set a JavaScript value as the pending exception";
  let arguments = (ins Dyn_ValueType:$value);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_TakeExceptionOp : Dyn_Op<"take_exception"> {
  let summary = "Read and clear the pending exception at a handler entry";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_ReturnExceptionOp : Dyn_Op<"return_exception", [Terminator]> {
  let summary = "Return to the caller with a pending exception";
  let assemblyFormat = "attr-dict";
  let hasVerifier = 1;
}

def Dyn_IsExceptionOp : Dyn_Op<"is_exception", [Pure]> {
  let summary = "Check whether a call returned the exception token";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_ReportExceptionOp : Dyn_Op<"report_exception", [Terminator, MemoryEffects<[Dyn_IOWrite]>]> {
  let summary = "Report the pending uncaught exception and exit";
  let arguments = (ins UnitAttr:$esm_startup);
  let assemblyFormat = "attr-dict";
}

include "tsllvm/Dialect/Dyn/DynScalarOps.td"
include "tsllvm/Dialect/Dyn/DynNumericBitOps.td"
include "tsllvm/Dialect/Dyn/DynIndexedAccessOps.td"
include "tsllvm/Dialect/Dyn/DynHeapOps.td"
include "tsllvm/Dialect/Dyn/DynNativeStorageOps.td"
include "tsllvm/Dialect/Dyn/DynClosureOps.td"
include "tsllvm/Dialect/Dyn/DynObjectOps.td"
include "tsllvm/Dialect/Dyn/DynCommonJSOps.td"
include "tsllvm/Dialect/Dyn/DynOwnDataOps.td"
include "tsllvm/Dialect/Dyn/DynNamespaceOps.td"
include "tsllvm/Dialect/Dyn/DynClassOps.td"
include "tsllvm/Dialect/Dyn/DynBindingOps.td"
include "tsllvm/Dialect/Dyn/DynThrowSiteOps.td"
include "tsllvm/Dialect/Dyn/DynArrayOps.td"
include "tsllvm/Dialect/Dyn/DynIteratorOps.td"
include "tsllvm/Dialect/Dyn/DynDisposalOps.td"
include "tsllvm/Dialect/Dyn/DynSuspensionOps.td"
include "tsllvm/Dialect/Dyn/DynAsyncOps.td"
include "tsllvm/Dialect/Dyn/DynProcessOps.td"
include "tsllvm/Dialect/Dyn/DynModuleEvaluationOps.td"
include "tsllvm/Dialect/Dyn/DynTest262Ops.td"
include "tsllvm/Dialect/Dyn/DynGuardOps.td"
include "tsllvm/Dialect/Dyn/DynIntrinsicOps.td"
include "tsllvm/Dialect/Dyn/DynIntlOps.td"
include "tsllvm/Dialect/Dyn/DynIntlDateOps.td"
include "tsllvm/Dialect/Dyn/DynIntlListOps.td"
include "tsllvm/Dialect/Dyn/DynIntlLocaleOps.td"
include "tsllvm/Dialect/Dyn/DynIntlNumberOps.td"
include "tsllvm/Dialect/Dyn/DynIntlPluralOps.td"
include "tsllvm/Dialect/Dyn/DynIntlSegmenterOps.td"
include "tsllvm/Dialect/Dyn/DynIntlDisplayOps.td"
include "tsllvm/Dialect/Dyn/DynIntlRelativeOps.td"
include "tsllvm/Dialect/Dyn/DynRegExpOps.td"
include "tsllvm/Dialect/Dyn/DynBigIntOps.td"
include "tsllvm/Dialect/Dyn/DynBinaryOps.td"
include "tsllvm/Dialect/Dyn/DynFfiOps.td"
include "tsllvm/Dialect/Dyn/DynStackOps.td"

#endif // TSLLVM_DIALECT_DYN_DYNOPS_TD
