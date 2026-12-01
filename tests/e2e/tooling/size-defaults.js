function left(x) {
  return x.valueOf() + 1;
}
function right(x) {
  return x.valueOf() + 1;
}
const callbacks = [left, right];
const receiver = { valueOf() { return 21; } };
console.log(callbacks[0](receiver), callbacks[1](receiver), left === right);
