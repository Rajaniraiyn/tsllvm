// RUN: { ! %tsllvm emit-mlir "$(dirname %s)/Inputs/eval-commonjs.cjs"; } 2>&1 | FileCheck %s

// CHECK: CommonJS wrapper binding `require` in direct eval
