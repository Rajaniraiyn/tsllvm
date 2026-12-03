// RUN: %tsllvm emit-mlir %e2e/functions/dynamic-constructor-syntax.js | FileCheck %s

// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(a // comment\0A) {\0Areturn a\0A}"
// CHECK: dyn.throw_error SyntaxError, "Unexpected token 'true'"
// CHECK: dyn.throw_error SyntaxError, "Unexpected number"
// CHECK: dyn.throw_error SyntaxError, "Unexpected token 'null'"
// CHECK: dyn.throw_error SyntaxError, "Unexpected number"
// CHECK: dyn.throw_error SyntaxError, "Unexpected string"
// CHECK: dyn.throw_error SyntaxError, "Unexpected reserved word"
// CHECK: dyn.throw_error SyntaxError, "Arg string terminates parameters early"
// CHECK: dyn.throw_error SyntaxError, "Unexpected token ')'"
// CHECK: dyn.throw_error SyntaxError, "Rest parameter may not have a default initializer"
// CHECK: dyn.throw_error SyntaxError, "Rest parameter must be last formal parameter"
