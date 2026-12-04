// Native stack exhaustion throws a catchable RangeError. Only the message is
// compared with Node; the depth reached differs. Every recursion is bounded:
// if the limit check is missing, the test fails at the bound instead of
// running away.
const BOUND = 1e6;
let depth = 0;
function enter() {
  if (++depth > BOUND) throw new Error("no stack overflow before the bound");
}
function direct(n) {
  return n === 0 ? 0 : 1 + direct(n - 1);
}

function even(n) {
  return n === 0 || odd(n - 1);
}

function odd(n) {
  return n !== 0 && even(n - 1);
}

const arrow = (n) => (enter(), n + arrow(n + 1));

class Node {
  get self() {
    enter();
    return this.self;
  }
  method() {
    enter();
    return this.method() + 1;
  }
}

function report(label, run) {
  depth = 0;
  try {
    console.log(label, run());
  } catch (error) {
    console.log(label, error instanceof RangeError, error.message);
  }
}

report("direct", () => direct(BOUND));
report("mutual", () => even(BOUND));
report("arrow", () => arrow(0));
report("getter", () => new Node().self);
report("method", () => new Node().method());

// A finally block runs on the way out of the overflow.
let unwound = 0;
function withFinally(n) {
  enter();
  try {
    return withFinally(n + 1);
  } finally {
    unwound++;
  }
}
report("finally", () => withFinally(0));
console.log("finally ran", unwound > 0);

// A catch near the limit can still call functions; the first handler with
// stack to spare returns.
function deepCatch(n) {
  enter();
  try {
    return deepCatch(n + 1);
  } catch (error) {
    if (n % 1000 === 0) return `${error.name}: ${error.message}`;
    throw error;
  }
}
report("deep catch", () => deepCatch(0));

// The limit is restored after the overflow.
report("again", () => direct(BOUND));
report("shallow", () => direct(1000));
