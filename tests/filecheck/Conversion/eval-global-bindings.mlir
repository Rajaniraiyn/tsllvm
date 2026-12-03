// RUN: %tsllvm build --script %e2e/eval/script-global-properties.js --emit=dyn -o - | FileCheck %s --check-prefix=SCRIPT
// RUN: %tsllvm emit-mlir %e2e/eval/module-globals/main.mjs | FileCheck %s --check-prefix=MODULE

// SCRIPT: dyn.global @g_lexical_{{[0-9]+}} {lexical}
// SCRIPT-NOT: dyn.global @g_visible
// SCRIPT: func.func @tsjs_main
// SCRIPT: dyn.realm.get "visible", 0
// SCRIPT: dyn.throw_error SyntaxError, "Identifier 'lexical' has already been declared"
// SCRIPT: func.func @tsjs_read_
// SCRIPT: dyn.realm.get "visible", 0
// SCRIPT: func.func @tsjs_dynamic.
// SCRIPT: dyn.realm.get "visible", 0

// MODULE: dyn.realm.get "publishedByEval", 0
// MODULE: dyn.realm.get "publishedByEval", 1
// MODULE: func.func @tsjs_eval.
// MODULE: dyn.intrinsic.call
