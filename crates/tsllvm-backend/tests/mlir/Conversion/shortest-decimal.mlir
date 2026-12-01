// RUN: %tsllvm build %e2e/numbers/shortest-decimal.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK: llvm.mlir.global private constant @{{.*}}("5e-324 1e-7 0.000001 100000000000000000000 1e+21 -0\0A\00")
