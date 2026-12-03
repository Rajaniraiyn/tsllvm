// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=int32-loop-multiply=true' | FileCheck %s --check-prefix=ON
// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=OFF --implicit-check-not=llvm.intr.smul.with.overflow
// RUN: tsllvm-opt %s --inline | FileCheck %s --check-prefix=INLINE --implicit-check-not=func.call
// RUN: %tsllvm build %e2e/bindings/int32-loop-multiply.js --emit=mlir-llvm -o - --pipeline='builtin.module(canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{int32-loop-multiply=true})' | FileCheck %s --check-prefix=SOURCE
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; node %e2e/bindings/int32-loop-multiply.js > "$tmp/node" && for encoding in nanbox jsc; do %tsllvm build %e2e/bindings/int32-loop-multiply.js -C "value-encoding=$encoding" --pipeline='builtin.module(canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{int32-loop-multiply=true})' -o "$tmp/program" && "$tmp/program" > "$tmp/native" && cmp "$tmp/node" "$tmp/native" || exit 1; done

// SOURCE-LABEL: llvm.func @tsjs_overflow_
// SOURCE: llvm.intr.smul.with.overflow
// SOURCE-LABEL: llvm.func @tsjs_signedZero_
// SOURCE: llvm.intr.smul.with.overflow
// SOURCE: llvm.fmul
// SOURCE-LABEL: llvm.func @tsjs_notANumber_
// SOURCE-NOT: llvm.intr.smul.with.overflow
// SOURCE: llvm.fmul

// ON-LABEL: llvm.func @multiply(
// ON: llvm.intr.smul.with.overflow
// ON: llvm.icmp "eq"
// ON: llvm.xor
// ON: llvm.icmp "slt"
// ON: llvm.and
// ON: llvm.cond_br {{.*}}, ^[[RESUME:bb[0-9]+]],
// ON: ^[[RESUME]]:
// ON: llvm.sitofp
// ON: llvm.br
// ON: llvm.fmul
// OFF-LABEL: llvm.func @multiply(
// OFF: llvm.fmul
func.func @multiply() -> !dyn.value {
  %index = dyn.local
  %product = dyn.local
  %zero = dyn.number 0.0
  %limit = dyn.number 3.0
  %factor = dyn.number -1.0
  dyn.store %zero, %index
  dyn.store %zero, %product
  cf.br ^header
^header:
  %i = dyn.load %index
  %value = dyn.load %product
  %cond = dyn.binary lt %i, %limit
  %again = dyn.truthy %cond
  cf.cond_br %again, ^body, ^exit
^body:
  %next = dyn.binary mul %value, %factor
  %inc = dyn.unary inc %i
  dyn.store %next, %product
  dyn.store %inc, %index
  cf.br ^header
^exit:
  return %value : !dyn.value
}

func.func private @leaf(%input: f64) -> f64 {
  %half = arith.constant 0.5 : f64
  %result = arith.mulf %input, %half : f64
  return %result : f64
}

// INLINE-LABEL: func.func @call_native(
// INLINE: arith.mulf
// INLINE: return
func.func @call_native(%input: f64) -> f64 {
  %result = func.call @leaf(%input) : (f64) -> f64
  return %result : f64
}
