// RUN: %tsllvm build %e2e/modules/modules-cjs-package-config/main.cjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/modules/modules-cjs-package-config/main.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// CHECK-LABEL: func.func @mod0.require
// CHECK: %[[CODE:[a-z0-9]+]] = dyn.string "ERR_INVALID_PACKAGE_CONFIG"
// CHECK-NEXT: %[[MESSAGE:[a-z0-9]+]] = dyn.string "Invalid package config {{.*}}mixed-exports/package.json.
// CHECK-NEXT: {{.*}}dyn.cjs.package_error %[[CODE]], %[[MESSAGE]]
// CHECK-LABEL: func.func @mod1.require
// CHECK: dyn.string "Invalid package config {{.*}}mixed-exports/package.json while importing file://{{.*}}self.cjs.
// CHECK-LABEL: func.func @mod0.resolve
// CHECK: dyn.string "ERR_INVALID_PACKAGE_CONFIG"
// CHECK: dyn.cjs.package_error
// NATIVE-LABEL: llvm.func @mod0.require
// NATIVE: llvm.call @tsllvm_rt_cjs_package_error
