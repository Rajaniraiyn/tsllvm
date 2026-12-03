function check(source) {
  try {
    console.log(eval(source) === source, (0, eval)(source) === source);
  } catch (error) {
    console.log(error instanceof EvalError, error.name, error.message);
  }
}
check(17);
check({ toString() { throw new Error("must not coerce"); } });
