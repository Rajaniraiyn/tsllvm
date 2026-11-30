// RUN: %tsllvm build %e2e/closures/inline-invoke.js --emit=llvm-ir -o - | FileCheck %s --check-prefix=LLVM
// RUN: %tsllvm build %e2e/closures/inline-invoke.js --emit=llvm-ir -o - --pipeline='builtin.module(canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{inline-invoke=false})' | FileCheck %s --check-prefix=OUTLINED

// LLVM: define{{.*}}@tsllvm_rt_invoke_not_callable(
// LLVM-LABEL: define{{.*}}@main(
// LLVM-NOT: call{{.*}}@tsllvm_rt_invoke(
// LLVM-DAG: call{{.*}}@tsllvm_rt_invoke_not_callable(
// LLVM-DAG: call{{.*}}i64 %{{[A-Za-z0-9_.]+}}(
// LLVM-NOT: call{{.*}}@tsllvm_rt_invoke(
// LLVM: }

// OUTLINED: define{{.*}}@tsllvm_rt_invoke_outlined(
// OUTLINED: define{{.*}}@main(
// OUTLINED: call{{.*}}@tsllvm_rt_invoke_outlined(
