// RUN: %tsllvm build %e2e/arrays/private-packed-index.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ON
// RUN: %tsllvm emit-mlir %e2e/arrays/private-packed-index.js | tsllvm-opt --canonicalize --tsllvm-localize-entry-slots --mem2reg --canonicalize --cse '--tsllvm-lower-to-llvm=private-packed-arrays=false' | FileCheck %s --check-prefix=OFF

// ON-LABEL: llvm.func @tsjs_packed_
// ON-NOT: llvm.call @tsllvm_rt_array_new
// ON: llvm.alloca {{.*}} x i32
// ON-NOT: llvm.call @tsllvm_rt_array_append
// ON: llvm.load {{.*}} : !llvm.ptr -> i32
// ON-NOT: llvm.call @tsllvm_rt_object_get
// ON-NOT: llvm.call @tsllvm_rt_object_set
// ON-LABEL: llvm.func @tsjs_generic_
// ON: llvm.call @tsllvm_rt_array_new
// ON: llvm.call @tsllvm_rt_object_get

// OFF-LABEL: llvm.func @tsjs_packed_
// OFF: llvm.call @tsllvm_rt_array_new
// OFF: llvm.call @tsllvm_rt_array_append
// OFF: llvm.call @tsllvm_rt_object_get
