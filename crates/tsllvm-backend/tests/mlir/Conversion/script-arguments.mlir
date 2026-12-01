// RUN: %tsllvm build %e2e/bindings/script-arguments.mjs --emit=dyn -o - | FileCheck %s --check-prefix=MODULE
// RUN: %tsllvm build "$(dirname %s)/Inputs/script-arguments.js" --script --emit=dyn -o - | FileCheck %s --check-prefix=SCRIPT

// MODULE: dyn.realm.get "arguments", 1
// MODULE: dyn.realm.get "arguments", 0
// MODULE: dyn.arguments.new
// SCRIPT: dyn.string "arguments"
// SCRIPT: dyn.intrinsic.call
// SCRIPT: dyn.realm.get "arguments", 0
// SCRIPT: dyn.realm.get "arguments", 1
