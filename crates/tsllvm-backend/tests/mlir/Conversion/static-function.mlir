// RUN: %tsllvm emit-mlir %e2e/functions/static-function.js | FileCheck %s
// CHECK: dyn.intrinsic.pristine [[ID:[0-9]+]]
// CHECK: dyn.realm.get "Function", 0
// CHECK: dyn.intrinsic.value [[ID]]
// CHECK: dyn.closure @[[ENTRY:tsjs_dynamic[.][0-9]+[.]tsjs_closure[.]1[.]entry]], "anonymous", "function anonymous(a\0A) {\0Areturn a + arguments[1]\0A}", 1, true
// CHECK: dyn.invoke
// CHECK: dyn.throw_error SyntaxError, "Unexpected token ')'"
// CHECK: dyn.throw_error SyntaxError, "Arg string terminates parameters early"
// CHECK: dyn.throw_error SyntaxError, "Duplicate parameter name not allowed in this context"
// CHECK: dyn.throw_error SyntaxError, "Illegal 'use strict' directive in function with non-simple parameter list"
// CHECK: dyn.throw_error SyntaxError, "Arg string terminates parameters early"
// CHECK: dyn.throw_error SyntaxError, "Rest parameter must be last formal parameter"
// CHECK: dyn.throw_error SyntaxError, "Strict mode code may not include a with statement"
// CHECK: dyn.intrinsic.call [[ID]]
// CHECK: dyn.construct {{.*}} "fromPrototype"
// CHECK: dyn.intrinsic.call [[ID]] ()
// CHECK: func.func @[[ENTRY]](
// CHECK: func.call @tsjs_dynamic.
// CHECK: dyn.realm.get "dynamicFunctionGlobal", 0
