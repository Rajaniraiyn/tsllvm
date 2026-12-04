// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=mlir-llvm -o - -C value-encoding=jsc | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=lie %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=dyn -o - | FileCheck %s --check-prefix=LIE
// RUN: TSLLVM_HINTS=lie:element %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=dyn -o - | FileCheck %s --check-prefix=LIE
// RUN: TSLLVM_HINTS=lie:scalar %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not=hinted_elements
// RUN: TSLLVM_HINTS=off %tsllvm build %e2e/tooling/hinted-array-elements.ts --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not=hinted_elements

// DYN-LABEL: func.func @tsjs_main
// DYN: dyn.object.get {{.*}} {hinted_elements = 0 : i64}
// DYN-LABEL: func.func @tsjs_arrayDifference_
// DYN: dyn.object.get {{.*}} {hinted_elements = 0 : i64}
// DYN: dyn.number_pair
// DYN: dyn.number_sub
// DYN: dyn.binary sub
// DYN-LABEL: func.func @tsjs_vector_
// DYN: dyn.object.get {{.*}} {hinted_elements = 10 : i64}

// NATIVE-LABEL: llvm.func @tsjs_arrayDifference_
// NATIVE: llvm.call @tsllvm_rt_object_get_elements_hinted
// NATIVE: llvm.fsub
// NATIVE: llvm.call @tsllvm_rt_binary_sub
// NATIVE-LABEL: llvm.func @tsjs_vector_
// NATIVE: %[[KIND:[0-9]+]] = llvm.mlir.constant(10 : i64)
// NATIVE: llvm.call @tsllvm_rt_object_get_elements_hinted({{.*}}, %[[KIND]])

// LIE: dyn.object.get {{.*}} {hinted_elements = 4294967295 : i64}
// OFF: dyn.object.get
