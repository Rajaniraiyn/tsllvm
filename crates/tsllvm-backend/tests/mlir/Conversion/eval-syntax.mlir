// RUN: %tsllvm emit-mlir %e2e/eval/syntax.js | FileCheck %s

// CHECK: dyn.throw_error SyntaxError, "Illegal break statement"
// CHECK: dyn.throw_error SyntaxError, "Undefined label 'other'"
// CHECK: dyn.throw_error SyntaxError, "Unexpected token 'export'"
// CHECK: dyn.throw_error SyntaxError, "Delete of an unqualified identifier in strict mode."
// CHECK: dyn.throw_error SyntaxError, "Octal literals are not allowed in strict mode."
// CHECK: dyn.throw_error SyntaxError, "Octal escape sequences are not allowed in strict mode."
// CHECK: dyn.throw_error SyntaxError, "Duplicate parameter name not allowed in this context"
// CHECK: dyn.throw_error SyntaxError, "Private field '#unknown' must be declared in an enclosing class"
// CHECK: dyn.throw_error SyntaxError, "Unexpected identifier 'a'"
// CHECK: dyn.throw_error SyntaxError, "Invalid regular expression flags"
// CHECK: func.call @[[HASHBANG:tsjs_eval\.[0-9]+\.tsjs_main]]() : () -> !dyn.value
// CHECK: dyn.throw_error SyntaxError, "Unexpected eval or arguments in strict mode"
// CHECK: func.func @[[HASHBANG]]()
// CHECK: dyn.number 0x4045000000000000
