function diagnose(create) {
  try {
    create();
  } catch (error) {
    console.log(error.name, error.message);
  }
}

const Build = Function;
const Generate = (function* () {}).constructor;
const Async = (async function () {}).constructor;

diagnose(() => Function(true, ""));
diagnose(() => new Build(12n, ""));
diagnose(() => Generate(null, ""));
diagnose(() => Async(".5", ""));
diagnose(() => Build("'name'", ""));
diagnose(() => Build("enum", ""));
diagnose(() => Build("a,)", ""));
diagnose(() => Build("a = )", ""));
diagnose(() => Build("...rest = []", ""));
diagnose(() => Build("a, ...rest,", ""));
console.log(Build("a // comment", "return a")(42));
