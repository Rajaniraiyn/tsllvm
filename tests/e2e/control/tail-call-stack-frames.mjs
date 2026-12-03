// Strict tail calls in a program that observes Error stacks. The depth stays
// within Node's stack, which has no proper tail calls; the Test262 tco cases
// check that the recursion runs in constant native stack.
const depth = 4000;

function countdown(n, total) {
  if (n === 0) return new Error(`done ${total}`);
  return countdown(n - 1, total + 1);
}

function pick(n) {
  return n >= 0 ? viaHelper : undefined;
}

// Returning a binding cannot throw or capture a stack.
function helper() {
  return viaHelper;
}

function viaHelper(n) {
  if (n === 0) return new Error("helper");
  const next = pick(n);
  return n % 2 ? next(n - 1) : helper()(n - 1);
}

function tagged(strings, n) {
  if (n === 0) return new Error(strings.raw.join("|"));
  return tagged`${n - 1}`;
}

const first = countdown(depth, 0);
console.log(first.message, first.stack.split("\n")[0]);
console.log(viaHelper(depth).message, tagged(null, depth).message);

function nonTail(n) {
  if (n === 0) return new Error("bottom").stack.split("\n").length > 1;
  const result = nonTail(n - 1);
  return result;
}
console.log(nonTail(100));
