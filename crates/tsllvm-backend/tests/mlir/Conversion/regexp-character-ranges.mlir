// RUN: %tsllvm build %e2e/regexp/regexp-character-ranges.js -O2 --emit=llvm-ir -o - | FileCheck %s

// CHECK-LABEL: define {{.*}}@tsllvm_rt_regexp_visit(
// CHECK: call {{.*}}@rx_first_visit(
// CHECK-LABEL: define {{.*}}@tsllvm_rt_regexp_character(
// CHECK-DAG: call {{.*}}@rx_character_class(
// CHECK-DAG: load i16, ptr
// CHECK: store i64
