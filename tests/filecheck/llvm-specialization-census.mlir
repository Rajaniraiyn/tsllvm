// RUN: %tsllvm build %e2e/../../bench/hot-array.js --emit=llvm-ir -o - --print=specialization -O2 2>&1 >/dev/null | FileCheck %s
// RUN: %tsllvm build %e2e/../../bench/hot-array.js --emit=llvm-ir -o - -O2 2>&1 | FileCheck %s --check-prefix=OFF --implicit-check-not=tsllvm.census --implicit-check-not=tsllvm-census-program --implicit-check-not="tsllvm specialization"

// The census numbers every runtime call of the lowered program before the
// runtime is linked and reports what the O2 pipeline did to each site.
// CHECK: tsllvm specialization {"programFunctions":{{[0-9]+}},"sites":{{[0-9]+}},"inlined":{{[0-9]+}},"removed":{{[0-9]+}},"cold":{{[0-9]+}},"general":{{[0-9]+}},"untaggedCalls":{{[0-9]+}},"blockers":{
// CHECK-SAME: "entries":[
// CHECK-SAME: {"callee":"tsllvm_rt_check_init","sites":8,"inlined":8,"removed":0,"cold":0,"general":0,"constantArgs":0,"body":true,
// CHECK-SAME: "residual":[
// CHECK-SAME: "loopClobbers":[
// CHECK-SAME: "remarks":{
// CHECK-SAME: "inline":{"passed":

// Without the report, the program carries no census tags.
// OFF: define {{.*}}@main(
