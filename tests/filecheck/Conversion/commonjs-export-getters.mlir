// RUN: %tsllvm build %e2e/modules/modules-cjs-export-getters/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=REQUIRE
// RUN: %tsllvm build %e2e/modules/modules-cjs-export-getter-import/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=IMPORT

// REQUIRE-LABEL: func.func @mod1.activate
// REQUIRE: ^save:
// REQUIRE: %completed = dyn.object.get %module, %exportKey
// REQUIRE: cf.cond_br %exportFailed, ^evict, ^remember
// REQUIRE: dyn.cjs.restore_exports %module
// REQUIRE: cf.cond_br %restoreFailed, ^return_error
// REQUIRE: ^exports(%record: !dyn.value):
// REQUIRE: dyn.object.get %record, %property

// IMPORT-LABEL: func.func @mod1.activate
// IMPORT: dyn.cjs.save_exports %module, %completed
// IMPORT: dyn.cjs.restore_exports %module
// IMPORT: %loadValue = dyn.object.get %module, %exportKey
// IMPORT: cf.cond_br %snapshot, ^snapshot_load_result, ^return_load_result
// IMPORT: dyn.cjs.save_exports %module, %loadValue
// IMPORT: dyn.cjs.take_exports %record
