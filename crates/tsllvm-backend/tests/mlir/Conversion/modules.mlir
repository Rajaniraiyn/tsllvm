// RUN: %tsllvm build %e2e/modules-exports/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=LIVE
// RUN: %tsllvm build %e2e/modules-cycle/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=CYCLE
// RUN: %tsllvm build %e2e/modules-builtins/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=BUILTIN
// RUN: %tsllvm build %e2e/modules-commonjs/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=REQUIRE
//
// LIVE-LABEL: func.func @mod0.eval
// LIVE: %[[IMPORT:.*]] = dyn.global_ref @mod2.binding0
// LIVE-NEXT: %[[VALUE:.*]] = dyn.load %[[IMPORT]]
// LIVE-NEXT: dyn.check_init %[[VALUE]], "value"
// LIVE: dyn.invoke
// LIVE: %[[NAMESPACE:.*]] = dyn.global_ref @mod2.binding0
// LIVE-NEXT: %[[CURRENT:.*]] = dyn.load %[[NAMESPACE]]
// LIVE-NEXT: dyn.check_init %[[CURRENT]], "value"
//
// CYCLE-LABEL: func.func @mod0.init
// CYCLE: dyn.hole
// CYCLE: dyn.closure @mod0.tsjs_early_
// CYCLE-LABEL: func.func @mod1.eval
// CYCLE: dyn.global_ref @mod0.binding
// CYCLE: dyn.check_init {{.*}}, "lateLet"
// CYCLE-LABEL: func.func @tsjs_main()
// CYCLE: func.call @mod0.init()
// CYCLE: func.call @mod1.init()
// CYCLE: func.call @mod0.load()
//
// BUILTIN-LABEL: func.func @mod0.eval
// BUILTIN-COUNT-4: dyn.print
//
// REQUIRE-LABEL: func.func @mod0.eval
// REQUIRE: func.call @mod1.load()
// REQUIRE: func.call @mod1.load()
// REQUIRE: func.call @mod3.load()
// REQUIRE: dyn.global_ref @mod4.binding0
//
// RUN: %tsllvm build %e2e/modules-namespace/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=NAMESPACE
// NAMESPACE-LABEL: func.func @mod1.namespace.get
// NAMESPACE: dyn.namespace.new
// NAMESPACE: dyn.object.define
// NAMESPACE-LABEL: func.func @mod1.namespace.export0
// NAMESPACE: dyn.global_ref @mod1.binding
//
// RUN: %tsllvm build %e2e/modules-builtins/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SAVED
// SAVED-LABEL: llvm.func @builtin.console.log.entry
// SAVED: llvm.call @tsllvm_rt_console_apply
