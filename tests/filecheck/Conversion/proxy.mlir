// RUN: tsllvm-opt %s --canonicalize --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=LAYOUT
// RUN: %tsllvm build %e2e/proxy/proxy-invocation.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: %tsllvm build %e2e/objects/reflect_direct.js --emit=llvm-ir -o - -O0 | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@proxy_
// RUN: %tsllvm build %e2e/objects/reflect_direct.js --emit=llvm-ir -o - -O2 | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@proxy_
// RUN: ir=$(%tsllvm build %e2e/proxy/proxy-global.js --emit=llvm-ir -o - -O0) && FileCheck %s --check-prefix=RETAINED --implicit-check-not=@tsllvm_rt_link_features <<< "$ir" && FileCheck %s --check-prefix=DISPATCH <<< "$ir"

// PRUNED: define{{.*}} @main(
// RETAINED-LABEL: define internal{{.*}} @lookup_property(
// RETAINED: [[KINDS:%[0-9]+]] = and i32 {{%[0-9]+}}, -2
// RETAINED-NEXT: [[IS_PROXY:%[0-9]+]] = icmp eq i32 [[KINDS]], {{[0-9]+}}
// RETAINED-NEXT: br i1 [[IS_PROXY]], label
// RETAINED-LABEL: {{^}}}

// DISPATCH: define internal{{.*}} @proxy_dispatch({{.*}}) {{.*}}#[[COLD:[0-9]+]]
// DISPATCH: attributes #[[COLD]] = { cold noinline

// LAYOUT-LABEL: llvm.func @ordinary_literal
// LAYOUT-NOT: llvm.call
// LAYOUT: llvm.return %arg0
func.func @ordinary_literal(%value: !dyn.value) -> !dyn.value {
  %key = dyn.string "value"
  %obj = dyn.object.new
  %defined = dyn.object.define %obj, %key, %value, 0
  %read = dyn.object.get %defined, %key
  return %read : !dyn.value
}

// LAYOUT-LABEL: llvm.func @unknown_receiver
// LAYOUT: llvm.call @tsllvm_rt_object_get
// LAYOUT: llvm.return
func.func @unknown_receiver(%value: !dyn.value) -> !dyn.value {
  %key = dyn.string "value"
  %read = dyn.object.get %value, %key
  return %read : !dyn.value
}

// ABI-LABEL: llvm.func @tsjs_main
// ABI: llvm.call @tsllvm_rt_construct
// ABI: llvm.call @tsllvm_rt_invoke
