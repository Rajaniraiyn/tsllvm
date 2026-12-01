// RUN: tsllvm-opt %s --canonicalize --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=LAYOUT
// RUN: %tsllvm build %e2e/proxy/proxy-invocation.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: %tsllvm build %e2e/objects/reflect_direct.js --emit=llvm-ir -o - -O0 | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@proxy_
// RUN: %tsllvm build %e2e/objects/reflect_direct.js --emit=llvm-ir -o - -O2 | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@proxy_
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/proxy/proxy-global.js --emit=llvm-ir -o "$temp/ir.ll" -O0 && FileCheck %s --check-prefix=RETAINED --implicit-check-not=@tsllvm_rt_link_features < "$temp/ir.ll" && FileCheck %s --check-prefix=LOOKUP < "$temp/ir.ll"

// PRUNED: define{{.*}} @main(
// RETAINED: define internal{{.*}} @proxy_dispatch({{.*}}) {{.*}}#[[COLD:[0-9]+]]
// RETAINED: attributes #[[COLD]] = { cold noinline
// LOOKUP-LABEL: define internal{{.*}} @lookup_property(
// LOOKUP: [[KINDS:%[0-9]+]] = and i32 {{%[0-9]+}}, -2
// LOOKUP-NEXT: [[IS_PROXY:%[0-9]+]] = icmp eq i32 [[KINDS]], {{[0-9]+}}
// LOOKUP-NEXT: br i1 [[IS_PROXY]], label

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
