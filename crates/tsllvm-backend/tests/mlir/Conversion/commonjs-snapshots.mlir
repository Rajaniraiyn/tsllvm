// RUN: %tsllvm build %e2e/modules/modules-cjs-snapshots/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod1.activate
// CHECK: dyn.cjs.save_exports %module, %completed
// CHECK: dyn.cjs.take_exports %record
// CHECK-LABEL: func.func @mod1.import
// CHECK: dyn.global_ref @mod1.import_error
// CHECK: func.call @mod1.load_snapshot()
// CHECK: dyn.object.own_export
// CHECK: dyn.take_exception
// CHECK: dyn.raise
