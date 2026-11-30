// RUN: %tsllvm emit-mlir %e2e/functions/dynamic-constructors.js | FileCheck %s

// CHECK: %[[FUNCTION:[^ ]+]] = dyn.intrinsic.value
// CHECK-NEXT: dyn.binary seq %[[ALIAS:[^,]+]], %[[FUNCTION]]
// CHECK: dyn.closure @tsjs_dynamic.{{.*}}.entry, "anonymous", "function anonymous(a\0A) {\0Areturn a + 2\0A}", 1, true
// CHECK: dyn.construct %[[ALIAS]]({{.*}}) "indirect"
// CHECK: dyn.closure @tsjs_dynamic.{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Areturn typeof anonymous\0A}", 0, true
// CHECK: dyn.closure @tsjs_dynamic.{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Areturn this === globalThis\0A}", 0, true
// CHECK: %[[GEN:[^ ]+]] = dyn.closure @[[GEN_BODY:tsjs_dynamic\.[0-9]+\.tsjs_closure\.1]].entry, "anonymous", "function* anonymous(a\0A) {\0Ayield a; return a + 1\0A}", 1, false
// CHECK-NEXT: dyn.generator.function %[[GEN]]
// CHECK: dyn.invoke {{.*}} "Generator"
// CHECK: %[[ASYNC:[^ ]+]] = dyn.closure @[[ASYNC_BODY:tsjs_dynamic\.[0-9]+\.tsjs_closure\.1]].entry, "anonymous", "async function anonymous(a\0A) {\0Areturn await a + 2\0A}", 1, false
// CHECK-NEXT: dyn.async.function %[[ASYNC]]
// CHECK: dyn.construct {{.*}} "Async"
// CHECK: %[[AG:[^ ]+]] = dyn.closure @[[AG_BODY:tsjs_dynamic\.[0-9]+\.tsjs_closure\.1]].entry, "anonymous", "async function* anonymous(a\0A) {\0Ayield await a; return a + 3\0A}", 1, false
// CHECK-NEXT: dyn.async_generator.function %[[AG]]
// CHECK: dyn.throw_error SyntaxError, "Unexpected token ')'"
// CHECK: dyn.throw_error SyntaxError, "Unexpected identifier 'yield'"
// CHECK: dyn.throw_error SyntaxError, "Yield expression not allowed in formal parameter"
// CHECK: dyn.throw_error SyntaxError, "Unexpected reserved word"
// CHECK: dyn.throw_error SyntaxError, "Illegal await-expression in formal parameters of async function"
// CHECK: func.func @[[GEN_BODY]](
// CHECK: dyn.generator.start
// CHECK: dyn.suspend
// CHECK: func.func @[[ASYNC_BODY]](
// CHECK: dyn.async.start
// CHECK: dyn.await
// CHECK: func.func @[[AG_BODY]](
// CHECK: dyn.async_generator.start
// CHECK: dyn.await
// CHECK: dyn.suspend
