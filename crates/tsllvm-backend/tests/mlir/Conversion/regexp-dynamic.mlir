// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-dynamic.js | FileCheck %s --check-prefix=FRONTEND

// FRONTEND: dyn.regexp.require
// FRONTEND: dyn.construct
// FRONTEND-NEXT: {{.*}}dyn.is_exception

// CHECK-NOT: tsllvm_regexp_compile_v1
// CHECK-LABEL: llvm.func @require_compiler
func.func @require_compiler() {
  // CHECK-NOT: regexp
  // CHECK: llvm.return
  dyn.regexp.require
  return
}

// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-dynamic-protocols.js | FileCheck %s --check-prefix=PROTOCOLS

// PROTOCOLS: dyn.construct_spread
// PROTOCOLS: dyn.invoke_spread

// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-computed.js | FileCheck %s --check-prefix=COMPUTED --implicit-check-not=dyn.regexp.require

// COMPUTED-DAG: dyn.realm.get "globalThis"
// COMPUTED-DAG: dyn.object.get
// COMPUTED-DAG: dyn.invoke {{.*}}[method]"
// COMPUTED-DAG: dyn.construct

// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-shared-matcher.js | FileCheck %s --check-prefix=SHARED
// SHARED: dyn.regexp.new @tsjs.regexp.0
// SHARED: dyn.regexp.require
// SHARED: dyn.construct
// SHARED-LABEL: func.func private @tsjs.regexp.0
// SHARED-DAG: dyn.regexp.step "truncate"
// SHARED-DAG: dyn.regexp.step "reference"
// SHARED-DAG: arith.cmpi ult
// SHARED: dyn.regexp.step "pop"
// SHARED-NEXT: cf.switch

// RUN: %tsllvm build %e2e/console/realm-console-link.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=tsllvm_regexp_compile_linked
// PRUNED: define {{.*}}@main(

// RUN: %tsllvm build %e2e/tooling/driver.js --link-arg=--sysroot=/ -O0 --emit=llvm-ir -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=tsllvm_regexp_compile_linked
// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs -O0 --emit=llvm-ir -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=tsllvm_regexp_compile_linked

// RUN: %tsllvm build %e2e/regexp/regexp-computed.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=RETAINED
// RETAINED: call {{.*}}@tsllvm_regexp_compile_linked(

// RUN: if [ "$(uname -s)" = Linux ]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; env -u TSLLVM_CC TSLLVM_REGEXP_ARCHIVE="$work/missing.a" %tsllvm build %e2e/console/realm-console-link.js -O2 --runtime-link=precompiled -o "$work/program" && "$work/program" | FileCheck %s --check-prefix=PRECOMPILED; fi
// PRECOMPILED: wrapped console 42

// RUN: if [ "$(uname -s)" = Linux ] && [[ $(uname -m) = x86_64 || $(uname -m) = aarch64 ]]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; if env -u TSLLVM_CC TSLLVM_REGEXP_ARCHIVE="$work/missing.a" %tsllvm build %e2e/regexp/regexp-computed.js -O2 --runtime-link=precompiled -o "$work/program" >"$work/log" 2>&1; then exit 1; fi; FileCheck %s --check-prefix=NEEDS-ARCHIVE < "$work/log"; fi
// NEEDS-ARCHIVE: TSLLVM_REGEXP_ARCHIVE: {{.*}}/missing.a is not a file

// RUN: %tsllvm build %e2e/regexp/regexp-replace-with-prototype-deletions.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=NO-ICU --implicit-check-not=tsllvm_icu_locale_case --implicit-check-not=tsllvm_icu_collator_at_locale
// NO-ICU: define {{.*}}@main(
