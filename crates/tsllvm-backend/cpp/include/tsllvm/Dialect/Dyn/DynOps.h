#ifndef TSLLVM_DIALECT_DYN_DYNOPS_H
#define TSLLVM_DIALECT_DYN_DYNOPS_H

#include "mlir/Bytecode/BytecodeOpInterface.h"
#include "mlir/Dialect/LLVMIR/LLVMTypes.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/Dialect.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/MemorySlotInterfaces.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"

#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"

#include "tsllvm/Dialect/Dyn/DynEnums.h.inc"

#define GET_ATTRDEF_CLASSES
#include "tsllvm/Dialect/Dyn/DynAttrs.h.inc"

#define GET_OP_CLASSES
#include "tsllvm/Dialect/Dyn/DynOps.h.inc"

#endif // TSLLVM_DIALECT_DYN_DYNOPS_H
