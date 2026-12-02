// RUN: tsllvm-opt %s --canonicalize --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=LOWERING
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -o - -O2 | FileCheck %s --check-prefix=HELLO --implicit-check-not=@tsllvm_rt_ --implicit-check-not=@malloc --implicit-check-not=@fflush
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -o - -O0 | FileCheck %s --check-prefix=HELLO-O0 --implicit-check-not=@malloc --implicit-check-not=@realloc --implicit-check-not=@fflush --implicit-check-not='@tsllvm_rt_console(' --implicit-check-not=@tsllvm_rt_console_one --implicit-check-not=@tsllvm_rt_string_lit
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/console/console_hello.js -o "$tmp/hello" && nm -a "$tmp/hello" | FileCheck %s --check-prefix=SYMBOLS --implicit-check-not=tsllvm_rt_ --implicit-check-not=malloc
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=mlir-llvm -o - --pipeline='builtin.module(tsllvm-lower-to-llvm{fold-console=false})' | FileCheck %s --check-prefix=UNFOLDED

// RUN: [ "$(uname -s)" = Linux ] || exit 77; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/console/console_hello.js --emit=obj --gc-sections -o "$tmp/hello.o" && readelf -SW "$tmp/hello.o" | FileCheck %s --check-prefix=SECTIONS

// SECTIONS-DAG: .text.main
// SECTIONS-DAG: .rodata.

// HELLO: c"hello world\0A\00"
// HELLO-LABEL: define {{.*}}@main(
// HELLO: call {{.*}}@write(i32 {{.*}}1, ptr {{.*}}, i64 {{.*}})
// HELLO-NOT: call {{.*}}@write(
// HELLO: ret i32 0
// HELLO-O0: c"hello world\0A\00"
// At -O0 the host write helper can remain out of line. The formatter,
// boxed argument creation and stream initialization are still dead.
// HELLO-O0-COUNT-1: call {{.*}}@write(i32 {{.*}}, ptr {{.*}}, i64 {{.*}})
// HELLO-O0-NOT: call {{.*}}@write(
// SYMBOLS: U write
// UNFOLDED-LABEL: llvm.func @tsjs_main
// UNFOLDED: llvm.call @tsllvm_rt_string_lit
// UNFOLDED: llvm.call @tsllvm_rt_console_one

// LOWERING-DAG: llvm.mlir.global private constant @{{.*}}("total 42\0A\00")
// LOWERING-DAG: llvm.mlir.global private constant @{{.*}}("Assertion failed: got null\0A\00")
// LOWERING-LABEL: llvm.func @folded
func.func @folded() {
  %msg = dyn.string "total %d"
  %six = dyn.number 6.0
  %seven = dyn.number 7.0
  %product = dyn.binary mul %six, %seven
  // LOWERING-NOT: llvm.call @tsllvm_rt_string_lit
  // LOWERING-NOT: llvm.call @tsllvm_rt_binary_mul
  // LOWERING: %[[OUT:.*]] = llvm.mlir.constant(1 : i32)
  // LOWERING: llvm.call @tsllvm_rt_console_write(%[[OUT]],
  dyn.print(%msg, %product)
  %no = dyn.bool false
  %assertion = dyn.string "got %s"
  %value = dyn.null
  // LOWERING: %[[ERR:.*]] = llvm.mlir.constant(2 : i32)
  // LOWERING: llvm.call @tsllvm_rt_console_write(%[[ERR]],
  dyn.print(%no, %assertion, %value) {method = #dyn.console_method<assert>}
  // LOWERING-NEXT: llvm.return
  return
}

// LOWERING-LABEL: llvm.func @dynamic
func.func @dynamic(%a: !dyn.value, %b: !dyn.value) {
  // LOWERING: llvm.alloca {{.*}} x i64
  // LOWERING: llvm.call @tsllvm_rt_console_one
  dyn.print(%a) {method = #dyn.console_method<error>}
  // LOWERING: llvm.store
  // LOWERING: llvm.store
  // LOWERING: llvm.call @tsllvm_rt_console(
  dyn.print(%a, %b)
  // LOWERING: llvm.call @tsllvm_rt_console_count(
  dyn.print(%a) {method = #dyn.console_method<count>}
  return
}
