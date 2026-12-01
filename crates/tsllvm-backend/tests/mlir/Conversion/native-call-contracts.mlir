// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=native-call-contracts=false' | FileCheck %s --check-prefix=OFF --implicit-check-not=llvm.noundef --implicit-check-not=llvm.dereferenceable --implicit-check-not=llvm.range
// RUN: %tsllvm build %e2e/bindings/native-call-contracts.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=IR

// IR-LABEL: define internal {{.*}}dereferenceable(32){{.*}}ptr @tsjs_closure.3(
// IR-SAME: ptr {{.*}}align 8 dereferenceable(32)
// IR-LABEL: define internal {{.*}}@tsjs_closure.4(
// IR-SAME: i1 noundef range(i1
// IR-LABEL: define internal noundef i64 @tsjs_closure.2(i64 noundef

module attributes {llvm.data_layout = "e-p:64:64"} {
  // CHECK-LABEL: llvm.func @boxed(
  // CHECK-SAME: i64 {llvm.noundef}) -> (i64 {llvm.noundef})
  // OFF-LABEL: llvm.func @boxed(
  // OFF-SAME: i64) -> i64
  func.func private @boxed(%value: !dyn.value) -> !dyn.value {
    return %value : !dyn.value
  }

  // CHECK-LABEL: llvm.func @text(
  // CHECK-SAME: !llvm.ptr {llvm.align = 8 : i64, llvm.dereferenceable = 32 : i64, llvm.nonnull, llvm.noundef})
  // CHECK-SAME: -> (!llvm.ptr {llvm.align = 8 : i64, llvm.dereferenceable = 32 : i64, llvm.nonnull, llvm.noundef})
  func.func private @text(%value: !dyn.value) -> !dyn.value {
    return %value : !dyn.value
  }

  // CHECK-LABEL: llvm.func @flag(
  // CHECK-SAME: i1 {llvm.noundef, llvm.range = #llvm.constant_range<i1,
  // CHECK-SAME: -> (i1 {llvm.noundef, llvm.range = #llvm.constant_range<i1,
  func.func private @flag(%value: !dyn.value) -> !dyn.value {
    %test = dyn.truthy %value
    cf.cond_br %test, ^normal, ^other
  ^normal:
    %result = dyn.bool false
    return %result : !dyn.value
  ^other:
    %result2 = dyn.bool false
    return %result2 : !dyn.value
  }

  func.func @test() -> !dyn.value {
    %one = dyn.number 1.0
    %string = dyn.string "abc"
    %true = dyn.bool true
    %a = func.call @boxed(%one) : (!dyn.value) -> !dyn.value
    %b = func.call @boxed(%string) : (!dyn.value) -> !dyn.value
    %c = func.call @text(%string) : (!dyn.value) -> !dyn.value
    %d = func.call @flag(%true) : (!dyn.value) -> !dyn.value
    return %d : !dyn.value
  }
}
