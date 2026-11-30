// RUN: %tsllvm build %e2e/tooling/c-library/library.mts --kind=staticlib --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/tooling/c-library/library.mts --kind=dylib --emit=llvm-ir -o - | FileCheck %s --check-prefix=ABI --implicit-check-not='define{{.*}} @main(' --implicit-check-not=@tsllvm_regexp_compile_linked
// RUN: %tsllvm build %e2e/tooling/c-library/library.mts --kind=staticlib --emit=h -o - | FileCheck %s --check-prefix=HEADER
// DYN-LABEL: func.func @tsllvm_c_add(%arg0: f64) -> f64
// DYN: func.call @tsllvm_rt_library_enter
// DYN: dyn.global_ref @mod0.binding
// DYN: dyn.box_scalar
// DYN: dyn.invoke
// DYN: dyn.is_exception
// DYN: dyn.number_pair %result, %result
// DYN: dyn.unbox_scalar
// ABI: define{{.*}} double @tsllvm_c_add(double
// ABI: define{{.*}} void @tsllvm_c_reset(double
// HEADER: double tsllvm_c_add(double);
// HEADER: void tsllvm_c_reset(double);
