let globalValue = 19;

function changeGlobal() {
  globalValue = "changed";
}

function observeGlobal(callback) {
  globalValue = 13;
  callback();
  return globalValue + 2;
}

function observeMappedArgument(value) {
  value = 5;
  arguments[0] = "mapped";
  return value + 2;
}

function observeCapture() {
  let value = 21;
  const update = () => { value = "captured"; };
  const before = value - 1;
  update();
  return [before, value + 2];
}

console.log(observeGlobal(changeGlobal));
console.log(observeMappedArgument(0));
console.log(observeCapture());
