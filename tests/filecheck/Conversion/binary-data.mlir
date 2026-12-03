// RUN: %tsllvm emit-mlir %e2e/binary/binary-data.js | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/binary/binary-data.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: %tsllvm emit-mlir %e2e/binary/typed-array-methods.js | FileCheck %s --check-prefix=ITER
// DYN-DAG: dyn.construct {{.*}} "ArrayBuffer"
// DYN-DAG: dyn.construct {{.*}} "DataView"
// DYN-DAG: dyn.realm.get "Float64Array", 0
// DYN-DAG: dyn.construct {{.*}} "Float64Array"
// DYN-DAG: dyn.object.get
// DYN-DAG: dyn.object.set
// ABI-DAG: llvm.call @tsllvm_rt_construct
// ABI-DAG: llvm.call @tsllvm_rt_object_get
// ABI-DAG: llvm.call @tsllvm_rt_object_set
// ITER: dyn.iterator.open
// ITER: dyn.iterator.step
// RUN: %tsllvm emit-mlir %e2e/binary/uint8-array-codec.js | FileCheck %s --check-prefix=CODEC
// CODEC-DAG: dyn.realm.get "Uint8Array", 0
// CODEC-DAG: dyn.string "fromHex"
// CODEC-DAG: dyn.string "setFromBase64"
// RUN: %tsllvm emit-mlir %e2e/binary/typed-array-bigint.js | FileCheck %s --check-prefix=BIG
// BIG-DAG: dyn.construct {{.*}} "BigInt64Array"
// BIG-DAG: dyn.construct {{.*}} "BigUint64Array"
// BIG-DAG: dyn.string "setBigUint64"
