function declare(
  ignored = eval("var extra = 5"),
  value = extra,
  read = () => extra,
) {
  console.log(ignored, value, extra, read());
  eval("var extra = 8");
  console.log(extra, read());
}
declare();

function parameterBinding(value = 2, read = () => value) {
  eval("var value = 3");
  console.log(value, read());
}
parameterBinding();

function bodyBinding(before = eval("typeof body"), bodyValue = eval("var body = 9; body")) {
  var body = 4;
  console.log(before, bodyValue, body);
}
bodyBinding();

function conflict(value = eval('console.log("unreachable"); var value = 2')) {}
try {
  conflict();
} catch (error) {
  console.log(error.name, error.message);
}

function ownArguments(read = () => arguments, name = eval("arguments[0]")) {
  eval("var arguments = 4");
  console.log(name, arguments === 4, read().length);
}
ownArguments();

const separateArguments = function (value = eval("var arguments = 'parameter'")) {
  let arguments;
  console.log(value, arguments);
};
separateArguments();
