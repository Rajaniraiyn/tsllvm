// difftest: disallow-string-codegen
function check(source) {
  try {
    console.log(eval(source) === source, (0, eval)(source) === source);
  } catch (error) {
    console.log(error instanceof EvalError, error.name, error.message);
  }
}
check("let value = 1;");
