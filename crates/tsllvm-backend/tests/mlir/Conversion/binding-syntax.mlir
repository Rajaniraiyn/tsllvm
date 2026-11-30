// RUN: %tsllvm build %e2e/bindings/switch-bindings.js --emit=dyn -o - | FileCheck %s --check-prefix=SWITCH
// RUN: %tsllvm build %e2e/bindings/object-binding-patterns.js --emit=dyn -o - | FileCheck %s --check-prefix=OBJECT
// RUN: %tsllvm build %e2e/bindings/parameter-defaults.js --emit=dyn -o - | FileCheck %s --check-prefix=PARAM
// RUN: %tsllvm build %e2e/bindings/object-binding-patterns.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LOWERED

// SWITCH-LABEL: func.func @tsjs_main
// SWITCH: dyn.binary seq
// SWITCH: cf.cond_br
// SWITCH: dyn.check_init {{.*}}, "skipped"
// SWITCH: dyn.closure @tsjs_read_

// OBJECT-LABEL: func.func @tsjs_main
// OBJECT: dyn.property.key
// OBJECT: dyn.object.get
// OBJECT: dyn.object.copy_data_properties {{.*}}({{.*}})
// OBJECT: dyn.for_in
// OBJECT: dyn.for_in.next

// PARAM-LABEL: func.func @tsjs_before_
// PARAM: dyn.hole
// PARAM: dyn.hole
// PARAM: dyn.binary seq
// PARAM: dyn.check_init {{.*}}, "b"
// PARAM: dyn.store

// LOWERED: llvm.call @tsllvm_rt_copy_data_properties

// RUN: %tsllvm build %e2e/bindings/arguments-bindings.js --emit=dyn -o - | FileCheck %s --check-prefix=ARGS
// ARGS-LABEL: func.func @tsjs_mapped_
// ARGS: dyn.arguments.new %self, %args, %argc, true
// ARGS: dyn.arguments.map {{.*}}, 0
// ARGS: dyn.arguments.map {{.*}}, 1
// ARGS-LABEL: func.func @tsjs_unmapped_
// ARGS: dyn.arguments.new %self, %args, %argc, false
// ARGS-NOT: dyn.arguments.map
// ARGS: dyn.binary seq

// RUN: %tsllvm build %e2e/bindings/annex-b-bindings.js --emit=dyn -o - | FileCheck %s --check-prefix=ANNEX
// ANNEX-LABEL: func.func @tsjs_activation_
// ANNEX: dyn.cell
// ANNEX: dyn.closure @tsjs_read_
// ANNEX: dyn.invoke
// ANNEX: dyn.print
// ANNEX: dyn.load
// ANNEX-NEXT: dyn.store

// RUN: %tsllvm build %e2e/modules/top-level-this.mjs --emit=dyn -o - | FileCheck %s --check-prefix=MODULE
// MODULE: %receiver = dyn.undefined
// MODULE: dyn.closure {{.*}}(%receiver)

// RUN: %tsllvm build %e2e/modules/top-level-this.cjs --emit=dyn -o - | FileCheck %s --check-prefix=CJS
// CJS-LABEL: func.func @mod0.eval(%wrapper: !dyn.value, %receiver_raw: !dyn.value)
// CJS-NEXT: %receiver = dyn.realm.sloppy_receiver %receiver_raw
// CJS: dyn.object.set %receiver
// CJS: dyn.closure {{.*}}(%receiver, %wrapper)
// CJS-LABEL: func.func @mod0.load
// CJS: func.call @mod0.eval(%wrapper, %initial)

// PARAM-LABEL: func.func @tsjs_discard_{{[0-9]+}}(%arg0: !dyn.value {dyn.ordinary})
// PARAM-NOT: %arg1
// PARAM: dyn.print

// RUN: %tsllvm build %e2e/modules/esm-binding-patterns/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=EXPORT
// EXPORT-LABEL: func.func @mod1.eval
// EXPORT: dyn.object.copy_data_properties
// EXPORT: dyn.store
