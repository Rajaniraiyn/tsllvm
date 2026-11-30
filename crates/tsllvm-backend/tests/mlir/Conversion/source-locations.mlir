// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=dyn -o - | tsllvm-opt --canonicalize --cse --mlir-print-debuginfo | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=dyn -o - | tsllvm-opt --canonicalize --cse --tsllvm-lower-to-llvm --mlir-print-debuginfo | FileCheck %s --check-prefix=LLVM

// The call in the dependency keeps its position after canonicalization and
// lowering, alongside the distinct call site in the importing source.
// DYN-DAG: dyn.print{{.*}}loc(#[[PRINT:loc[0-9]+]])
// DYN-DAG: func.call @{{[^ (]*report[^ (]*}}{{.*}}loc(#[[CALL:loc[0-9]+]])
// DYN-DAG: #[[PRINT]] = loc("{{.*}}/report.mjs":2:3)
// DYN-DAG: #[[CALL]] = loc("{{.*}}/main.mjs":2:1)

// LLVM-DAG: llvm.call @tsllvm_rt_console({{.*}}loc(#[[PRINT:loc[0-9]+]])
// LLVM-DAG: llvm.call @{{[^ (]*report[^ (]*}}{{.*}}loc(#[[CALL:loc[0-9]+]])
// LLVM-DAG: #[[PRINT]] = loc("{{.*}}/report.mjs":2:3)
// LLVM-DAG: #[[CALL]] = loc("{{.*}}/main.mjs":2:1)
