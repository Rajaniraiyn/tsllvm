// RUN: %tsllvm build %e2e/numbers/shortest-decimal.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm run --runtime-link=bitcode -O0 %e2e/numbers/shortest-decimal.js | FileCheck %s --check-prefix=NATIVE

// CHECK: llvm.mlir.global private constant @{{.*}}("5e-324 1e-7 0.000001 100000000000000000000 1e+21 -0\0A\00")
// NATIVE: 5e-324 5e-324 5e-324
// NATIVE-NEXT: 1e-323 1e-323 1e-323
