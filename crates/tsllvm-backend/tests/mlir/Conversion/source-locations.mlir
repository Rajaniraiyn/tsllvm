// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=dyn -o - | tsllvm-opt --canonicalize --cse --mlir-print-debuginfo | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=dyn -o - | tsllvm-opt --canonicalize --cse --tsllvm-lower-to-llvm --mlir-print-debuginfo | FileCheck %s --check-prefix=LLVM

// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=llvm-ir -o - -O0 -C debuginfo=1 | FileCheck %s --check-prefix=LINE
// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=llvm-ir -o - -O0 -g | FileCheck %s --check-prefix=FULL
// RUN: %tsllvm build %e2e/tooling/locations/main.mjs --emit=llvm-ir -o - -O0 -C debuginfo=0 | FileCheck %s --check-prefix=OFF --implicit-check-not='!DICompileUnit'

// LINE: !DICompileUnit({{.*}}emissionKind: LineTablesOnly
// LINE-DAG: !DIFile(filename: "report.mjs"
// LINE-DAG: !DILocation(line: 2, column: 3,
// FULL: !DICompileUnit({{.*}}emissionKind: FullDebug
// OFF: define{{.*}} @main(

// The call in the dependency keeps its position after canonicalization and
// lowering, alongside the distinct call site in the importing source.
// DYN: dyn.invoke {{.*}}"report" loc(#[[CALL:loc[0-9]+]])
// DYN-LABEL: func.func @mod1.tsjs_report_
// DYN: dyn.print{{.*}}loc(#[[PRINT:loc[0-9]+]])
// DYN-DAG: #[[PRINT]] = loc("{{.*}}/report.mjs":2:3)
// DYN-DAG: #[[CALL]] = loc("{{.*}}/main.mjs":2:1)

// LLVM: llvm.call @tsllvm_rt_invoke_inline({{.*}}loc(#[[CALL:loc[0-9]+]])
// LLVM-LABEL: llvm.func @mod1.tsjs_report_
// LLVM: llvm.call @tsllvm_rt_console({{.*}}loc(#[[PRINT:loc[0-9]+]])
// LLVM-DAG: #[[PRINT]] = loc("{{.*}}/report.mjs":2:3)
// LLVM-DAG: #[[CALL]] = loc("{{.*}}/main.mjs":2:1)
