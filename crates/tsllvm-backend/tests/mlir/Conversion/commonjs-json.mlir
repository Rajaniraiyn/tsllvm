// RUN: %tsllvm build %e2e/modules/modules-cjs-json/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.require
// CHECK: %[[BLOCKED_CODE:[a-z0-9]+]] = dyn.string "ERR_PACKAGE_PATH_NOT_EXPORTED"
// CHECK: %[[BLOCKED:[a-z0-9]+]] = dyn.string "Package subpath './other.json'{{.*}}fixture-json/package.json"
// CHECK-NEXT: {{.*}}dyn.cjs.package_error %[[BLOCKED_CODE]], %[[BLOCKED]]
// CHECK-LABEL: func.func @mod1.eval
// CHECK: %[[TEXT:[a-z0-9]+]] = dyn.string "{{.*}}require condition
// CHECK-NEXT: %[[PARSED:[a-z0-9]+]] = dyn.intrinsic.call {{[0-9]+}} (%[[TEXT]])
// CHECK-NEXT: dyn.is_exception %[[PARSED]]
// CHECK: dyn.take_exception
// CHECK: dyn.raise
// CHECK: dyn.object.define {{.*}}, %[[PARSED]], 0
// CHECK-LABEL: func.func @mod1.load
// CHECK: func.call @cjs.cache.get()
// CHECK: %[[SELF_CODE:[a-z0-9]+]] = dyn.string "ERR_PACKAGE_PATH_NOT_EXPORTED"
// CHECK: %[[SELF:[a-z0-9]+]] = dyn.string "Package subpath './other.json'{{.*}}fixture-json/package.json imported from {{.*}}self-path.cjs"
// CHECK-NEXT: {{.*}}dyn.cjs.package_error %[[SELF_CODE]], %[[SELF]]
// CHECK-LABEL: func.func @mod0.resolve
// CHECK: %[[RESOLVE_CODE:[a-z0-9]+]] = dyn.string "ERR_PACKAGE_PATH_NOT_EXPORTED"
// CHECK: %[[RESOLVE:[a-z0-9]+]] = dyn.string "Package subpath './other.json'{{.*}}fixture-json/package.json"
// CHECK-NEXT: {{.*}}dyn.cjs.package_error %[[RESOLVE_CODE]], %[[RESOLVE]]
