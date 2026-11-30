function countdown(keepGoing) {
  let n = 5;
  let result = 0;
  while (keepGoing(result)) {
    result = n - 1;
    n = result;
  }
  return result;
}
console.log(countdown(n => n === 0 || n > 2));

function copyCapture(flag) {
  const value = flag ? 9 : 12;
  return () => value;
}
console.log(copyCapture(false)());

function assignConst() {
  const value = 1;
  try {
    value = (console.log("rhs"), 2);
  } catch (error) {
    console.log(error.name);
  }
}
assignConst();

function earlyGlobalRead() {
  return late;
}
try {
  console.log(earlyGlobalRead(), console.log("unreachable"));
} catch (error) {
  console.log(error.message);
}
let late = 8;
console.log(earlyGlobalRead());

function iteration() {
  const captures = [];
  for (let i = 0; i < 2; i++) {
    try {
      if (i) console.log(value);
    } catch (error) {
      console.log(error.message);
    }
    let value = i;
    captures.push(() => ++value);
  }
  console.log(captures[0](), captures[1](), captures[0]());
}
iteration();

/** @param {number} right */
function partialGuard(right, flag) {
  const left = flag ? 9 : 12;
  return left - right;
}
console.log(partialGuard("2", true), partialGuard(null, false));
