// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-number-entry.ts --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-number-entry.ts --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-number-entry.ts --emit=mlir-llvm -o - -C value-encoding=jsc | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=off %tsllvm build %e2e/tooling/hinted-number-entry.ts --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not='.number('

// DYN-LABEL: func.func @tsjs_affine_
// DYN: %[[NUMBERS:[a-zA-Z0-9]+]] = dyn.number_pair %arg0, %arg1
// DYN: cf.cond_br %[[NUMBERS]], ^[[HIT:[a-zA-Z0-9]+]], ^[[MISS:[a-zA-Z0-9]+]]
// DYN: ^[[HIT]]:
// DYN: dyn.unbox_scalar %arg0 : f64
// DYN: dyn.unbox_scalar %arg1 : f64
// DYN: func.call @tsjs_affine_{{.*}}.number({{.*}}) : (f64, f64) -> f64
// DYN: dyn.box_scalar {{.*}} : f64
// DYN: ^[[MISS]]:
// DYN: dyn.binary mul
// DYN: dyn.binary add
// DYN-LABEL: func.func private @tsjs_affine_{{.*}}.number(
// DYN: arith.mulf
// DYN: arith.addf
// DYN: return {{.*}} : f64

// NATIVE-LABEL: llvm.func @tsjs_affine_
// NATIVE: llvm.icmp
// NATIVE: llvm.cond_br
// NATIVE: llvm.call @tsjs_affine_{{.*}}.number({{.*}}) : (f64, f64) -> f64
// NATIVE: llvm.call @tsllvm_rt_binary_mul
// NATIVE: llvm.call @tsllvm_rt_binary_add
// NATIVE-LABEL: llvm.func {{.*}}@tsjs_affine_{{.*}}.number(
// NATIVE: llvm.fmul
// NATIVE: llvm.fadd

// OFF: dyn.binary add
