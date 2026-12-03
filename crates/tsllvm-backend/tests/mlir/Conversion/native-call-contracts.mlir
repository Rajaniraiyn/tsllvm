// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=native-call-contracts=false' | FileCheck %s --check-prefix=OFF --implicit-check-not=llvm.noundef --implicit-check-not=llvm.dereferenceable --implicit-check-not=llvm.range
// RUN: %tsllvm build %e2e/bindings/native-call-contracts.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=IR
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=check-llvm-facts=true' | FileCheck %s --check-prefix=CHECKED
// RUN: TSLLVM_HINTS=lie %tsllvm build %e2e/bindings/checked-string-facts.ts --emit=llvm-ir -O0 -o - -C llvm-facts=check | FileCheck %s --check-prefix=CHECKED-IR

// IR-LABEL: define internal {{.*}}dereferenceable(32){{.*}}ptr @tsjs_closure.3(
// IR-SAME: ptr {{.*}}align 8 dereferenceable(32)
// IR-LABEL: define internal {{.*}}@tsjs_closure.4(
// IR-SAME: i1 noundef range(i1
// IR-LABEL: define internal noundef i64 @tsjs_closure.2(i64 noundef

// CHECKED-IR-LABEL: define internal ptr @tsjs_closure.2(
// CHECKED-IR-SAME: ptr %{{[^,)]+}})
// CHECKED-IR: icmp ne ptr {{.*}}, null
// CHECKED-IR: ptrtoaddr ptr {{.*}} to i64
// CHECKED-IR: and i64 {{.*}}, 7
// CHECKED-IR: icmp eq i64 {{.*}}, 0
// CHECKED-IR: br i1
// CHECKED-IR: ret ptr
// CHECKED-IR: call void @llvm.trap()
// CHECKED-IR-NEXT: unreachable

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
  // CHECKED-LABEL: llvm.func @text(
  // CHECKED-SAME: %[[PTR:[a-zA-Z0-9_]+]]: !llvm.ptr) -> !llvm.ptr
  // CHECKED: %[[NONNULL:.*]] = llvm.icmp "ne" %[[PTR]],
  // CHECKED: %[[BITS:.*]] = llvm.ptrtoaddr %[[PTR]]
  // CHECKED: %[[MASK:.*]] = llvm.mlir.constant(7 : i64)
  // CHECKED: %[[LOW:.*]] = llvm.and %[[BITS]], %[[MASK]]
  // CHECKED: %[[ALIGNED:.*]] = llvm.icmp "eq" %[[LOW]],
  // CHECKED: %[[VALID:.*]] = llvm.and %[[NONNULL]], %[[ALIGNED]]
  // CHECKED: llvm.cond_br %[[VALID]], ^{{bb[0-9]+}}, ^[[TRAP:bb[0-9]+]]
  // CHECKED: llvm.icmp "ne"
  // CHECKED: llvm.ptrtoaddr
  // CHECKED: llvm.cond_br {{.*}}, ^[[TRAP]]
  // CHECKED: llvm.return
  // CHECKED: ^[[TRAP]]:
  // CHECKED: llvm.call_intrinsic "llvm.trap"()
  // CHECKED-NEXT: llvm.unreachable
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
