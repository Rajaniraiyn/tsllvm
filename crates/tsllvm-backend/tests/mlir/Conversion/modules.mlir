// RUN: %tsllvm build %e2e/modules/modules-exports/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=LIVE
// RUN: %tsllvm build %e2e/modules/modules-cycle/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=CYCLE
// RUN: %tsllvm build %e2e/modules/modules-builtins/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=BUILTIN
// RUN: %tsllvm build %e2e/modules/modules-commonjs/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=REQUIRE
//
// LIVE-LABEL: func.func @mod0.eval
// LIVE: %[[IMPORT:.*]] = dyn.global_ref @mod2.binding0
// LIVE-NEXT: %[[VALUE:.*]] = dyn.load %[[IMPORT]]
// LIVE-NEXT: dyn.check_init %[[VALUE]], "value"
// LIVE: dyn.invoke
// LIVE: %[[NSREF:.*]] = dyn.global_ref @mod2.binding0
// LIVE-NEXT: %[[CURRENT:.*]] = dyn.load %[[NSREF]]
// LIVE-NEXT: dyn.check_init %[[CURRENT]], "value"
//
// CYCLE: dyn.global @mod0.binding{{[0-9]+}} {lexical}
// CYCLE-LABEL: func.func @mod0.init
// CYCLE-NOT: dyn.hole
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
// BUILTIN: dyn.builtin.get 0, 1
// BUILTIN: dyn.invoke
// BUILTIN-LABEL: func.func @mod0.load
// BUILTIN: dyn.builtin.link 0
//
// REQUIRE-LABEL: func.func @mod0.eval
// REQUIRE: func.call @mod1.load()
// REQUIRE: func.call @mod1.load()
// REQUIRE: func.call @mod3.load()
// REQUIRE: dyn.global_ref @mod4.binding0
//
// RUN: %tsllvm build %e2e/modules/modules-namespace/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=NAMESPACE
// NAMESPACE-LABEL: func.func @mod0.eval
// NAMESPACE: dyn.global_ref @mod1.binding
// NAMESPACE: dyn.string "toStringTag"
// NAMESPACE: dyn.string "ownKeys"
// NAMESPACE: dyn.string "getOwnPropertySymbols"
// NAMESPACE-LABEL: func.func @mod1.namespace.get
// NAMESPACE: dyn.namespace.new
// NAMESPACE: dyn.namespace.export {{.*}}, @mod1.namespace.export0
// NAMESPACE-LABEL: func.func @mod1.namespace.export0
// NAMESPACE: dyn.global_ref @mod1.binding
//
// RUN: %tsllvm build %e2e/modules/modules-namespace/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// NATIVE-LABEL: llvm.func @mod1.namespace.get
// NATIVE: %[[NS:.*]] = llvm.call @tsllvm_rt_namespace_new() : () -> i64
// NATIVE: %[[READER:.*]] = llvm.mlir.addressof @mod1.namespace.export0
// NATIVE: llvm.call @tsllvm_rt_namespace_export(%[[NS]], %{{[^,]+}}, %[[READER]], %{{[^)]+}}) : (i64, i64, !llvm.ptr, i64) -> ()
// NATIVE-NOT: llvm.call @tsllvm_rt_closure
// NATIVE-LABEL: llvm.func @mod1.namespace.export0() -> i64
//
// RUN: %tsllvm build %e2e/modules/namespace-descriptors/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=MARKER
// MARKER: dyn.namespace.marker
//
// RUN: %tsllvm build %e2e/modules/modules-builtins/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SAVED
// SAVED-LABEL: llvm.func @mod0.eval
// SAVED: llvm.call @tsllvm_rt_builtin_console
// SAVED: llvm.call @tsllvm_rt_builtin_console
//
// RUN: %tsllvm build %e2e/modules/modules-builtin-patch/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=WATCH
// WATCH-LABEL: func.func @mod{{[0-9]+}}.tsjs_report_
// WATCH: dyn.intrinsic.pristine 0
// WATCH: cf.cond_br
// WATCH: dyn.realm.get "console", 0
// WATCH: dyn.object.get
// WATCH: dyn.print
// WATCH: dyn.invoke
//
// RUN: ( ! %tsllvm build %e2e/modules/_diagnostics/ambiguous.mjs --emit=dyn -o - 2>&1 ) | FileCheck %s --check-prefix=AMBIGUOUS
// AMBIGUOUS: ResolutionError: SyntaxError:
// AMBIGUOUS-SAME: conflicting star exports for "clash"
//
// RUN: ( ! %tsllvm build %e2e/modules/_diagnostics/chain.mjs --emit=dyn -o - 2>&1 ) | FileCheck %s --check-prefix=CHAIN
// CHAIN: missing-extension.mjs:1:8: error[TSL1002]: cannot resolve "./left": ERR_MODULE_NOT_FOUND
// CHAIN-NEXT: import './left';
// CHAIN-NEXT: ^
// CHAIN-NEXT: imported from {{.*}}chain.mjs:1:8
//
// RUN: %tsllvm build %e2e/modules/_diagnostics/dynamic.mjs --emit=dyn -o - | FileCheck %s --check-prefix=DYNAMIC
// DYNAMIC: dyn.async.import_string
// DYNAMIC: dyn.string "./features/a.mjs"
// DYNAMIC: dyn.async.import @mod1.load, @mod1.namespace.get
// DYNAMIC: dyn.string "./features/b.mjs"
// DYNAMIC: dyn.async.import @mod2.load, @mod2.namespace.get
// DYNAMIC: dyn.async.import_missing
//
// RUN: ( ! %tsllvm build %e2e/modules/_diagnostics/builtin.mjs --emit=dyn -o - 2>&1 ) | FileCheck %s --check-prefix=UNKNOWN
// UNKNOWN: not supported yet: built-in export "impossibleExport" in node:console
//
// RUN: %tsllvm build %e2e/modules/modules-cjs-import/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=SNAPSHOT
// SNAPSHOT-LABEL: func.func @mod{{[0-9]+}}.import()
// SNAPSHOT: func.call @mod{{[0-9]+}}.load_snapshot()
// SNAPSHOT: dyn.object.own_export

// RUN: %tsllvm build %e2e/modules/modules-cycle/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=CYCLE-LOWERED
// CYCLE-LOWERED-LABEL: llvm.func @mod1.eval
// CYCLE-LOWERED: llvm.mlir.addressof @tsjs.g.mod0.binding
// CYCLE-LOWERED: llvm.load
// CYCLE-LOWERED: llvm.call @tsllvm_rt_check_init
