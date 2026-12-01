// RUN: %tsllvm build %e2e/binary/typed-storage-kernels.js --emit=llvm-ir -O0 -o - | FileCheck %s

// CHECK-DAG: call i16 @llvm.bswap.i16
// CHECK-DAG: call i32 @llvm.bswap.i32
// CHECK-DAG: call i64 @llvm.bswap.i64
// CHECK-DAG: load i64, ptr {{.*}}, align 1
// CHECK-DAG: store i64 {{.*}}, ptr {{.*}}, align 1
// CHECK-DAG: call void @llvm.memset
// CHECK-DAG: fcmp oeq double
