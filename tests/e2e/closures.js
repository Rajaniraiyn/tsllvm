function counter(start) {
  let n = start;
  return (step) => n += step;
}

function adder(amount) {
  return function (x) { return amount + x; };
}

const compose = (f, g) => (x) => f(g(x));
const count = counter(10);
const other = counter(20);
console.log(count(1), other(2), count(3));
console.log(compose(adder(3), adder(4))(10));

function shared() {
  let n = 0;
  function read() { return n; }
  function write(v) { n = v; }
  return (set, value) => set ? write(value) : read();
}

const access = shared();
console.log(access(false), access(true, 7), access(false));

const factorial = function recur(n) {
  return n < 2 ? 1 : n * recur(n - 1);
};
console.log(factorial(6));

function recursiveClosure() {
  const recur = (n) => n < 2 ? 1 : n * recur(n - 1);
  return recur;
}
console.log(recursiveClosure()(5));

function forward() {
  const f = () => x;
  const x = 42;
  return f;
}
console.log(forward()());

function mutual() {
  let times = 0;
  function even(n) {
    times++;
    return n === 0 ? times : odd(n - 1);
  }
  function odd(n) {
    times++;
    return n === 0 ? times : even(n - 1);
  }
  return even;
}
const even = mutual();
console.log(even(4), even(3));

function shadow(x) {
  const outer = () => x;
  {
    const x = 99;
    const inner = () => () => x;
    console.log(outer(), inner()());
  }
  return outer;
}
console.log(shadow(3)());

console.log((function (x) { return x * 3; })(7), (() => 12)());

function declared(a, b) { return a + ':' + b; }
const declaredValue = declared;
console.log(typeof declared, typeof declaredValue, declaredValue === declared);
console.log(declaredValue(1), declaredValue(2, 3, 4), declared(4, 5, 6));

let callee = (x) => 'original:' + x;
function switchCallee() {
  callee = () => 'replacement';
  return 'argument';
}
console.log(callee(switchCallee()), callee());
console.log(typeof (() => 1), !!declaredValue, declaredValue !== (() => 1));
console.log(declaredValue, '%j', factorial);
console.log('%s %j %d %O', factorial, factorial, factorial, factorial);
const literal = () => 2;
console.log('' + literal, literal == '() => 2', literal < 'z');
