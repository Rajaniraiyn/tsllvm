// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-LABEL: llvm.func @objects(
func.func @objects(%input: !dyn.value, %key: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_object_new()
  %object = dyn.object.new
  // CHECK: llvm.call @tsllvm_rt_property_key
  %string = dyn.property.key %key
  // CHECK: llvm.call @tsllvm_rt_object_define({{.*}}) : (i64, i64, i64, i64) -> i64
  %defined = dyn.object.define %object, %string, %input, 0
  // CHECK: llvm.mlir.addressof @tsjs.cache.
  // CHECK: llvm.call @tsllvm_rt_object_get({{.*}}) : (i64, i64, !llvm.ptr) -> i64
  %got = dyn.object.get %object, %key
  // CHECK: llvm.call @tsllvm_rt_object_set
  %assigned = dyn.object.set %object, %key, %got, 1
  // CHECK: llvm.call @tsllvm_rt_object_has
  %has = dyn.object.has %key, %object
  // CHECK: llvm.call @tsllvm_rt_object_delete({{.*}}) : (i64, i64, i64) -> i64
  %deleted = dyn.object.delete %object, %key, 1
  // CHECK: %[[CURSOR:[^ ]+]] = llvm.call @tsllvm_rt_for_in({{.*}}) : (i64) -> !llvm.ptr
  %iterator = dyn.for_in %object
  // CHECK: llvm.call @tsllvm_rt_for_in_next(%[[CURSOR]]) : (!llvm.ptr) -> i64
  %next = dyn.for_in.next %iterator
  // CHECK: llvm.call @tsllvm_rt_realm_get
  %constructor = dyn.realm.get "TypeError", 0
  // CHECK: llvm.call @tsllvm_rt_construct
  %error = dyn.construct %constructor(%next) "Error"
  // CHECK: llvm.call @tsllvm_rt_invoke
  %called = dyn.invoke %input, %object(%error) "object.method"
  // CHECK: llvm.call @tsllvm_rt_instanceof
  %instance = dyn.instanceof %error, %constructor
  return %instance : !dyn.value
}
