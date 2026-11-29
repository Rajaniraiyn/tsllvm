function* counter(a = 1) {
  console.log("body");
  try {
    const next = yield a;
    yield next + 1;
  } catch (value) {
    yield value;
  } finally {
    yield "cleanup";
  }
  return "done";
}
const iterator = counter();
console.log("created", iterator[Symbol.iterator]() === iterator);
let result = iterator.next("ignored");
console.log(result.value, result.done);
result = iterator.next(4);
console.log(result.value, result.done);
result = iterator.throw("caught");
console.log(result.value, result.done);
result = iterator.return(10);
console.log(result.value, result.done);
result = iterator.next();
console.log(result.value, result.done);
result = iterator.next();
console.log(result.value, result.done);
console.log(counter().return(8).value);

let calls = 0;
function* eager(a = ++calls) { yield a; }
const suspended = eager();
console.log("parameters", calls, suspended.next().value);

function* inner() {
  try {
    yield "first";
    yield "second";
  } finally {
    console.log("closed");
  }
  return "finished";
}
function* outer() {
  const value = yield* inner();
  return value + "!";
}
for (const value of outer()) {
  console.log(value);
  break;
}
const delegation = outer();
console.log(delegation.next().value, delegation.next().value, delegation.next().value);

const object = {
  base: 6,
  *method() { yield this.base; },
};
console.log(object.method().next().value);
class Source {
  *values(...items) { yield* items; }
}
console.log([...new Source().values(8, 9)]);

let active;
function* reentry() {
  try {
    active.next();
  } catch (error) {
    yield error.name;
  }
}
active = reentry();
console.log(active.next().value, active.next().done);

function* live(start) {
  let sum = start;
  for (const n of [1, 2, 3]) {
    sum += n + (yield sum);
  }
  return sum;
}
const counting = live(10);
console.log(counting.next().value, counting.next(2).value, counting.next(3).value, counting.next(4).value);

const forwarded = { get done() { console.log("read delegated done"); return false; }, value: 12 };
const custom = {
  [Symbol.iterator]() {
    return {
      next(value) {
        console.log("delegated next", arguments.length, value);
        return forwarded;
      },
      throw(value) {
        console.log("delegated throw", value);
        return { done: true, value: 13 };
      },
      return(value) {
        console.log("delegated return", value);
        return { done: true, value: 14 };
      },
    };
  },
};
function* forward() {
  return (yield* custom) + 1;
}
const throwing = forward();
console.log("identity", throwing.next(5) === forwarded);
console.log(throwing.throw(9).value);
const returning = forward();
returning.next();
console.log(returning.return(7).value);
try {
  outer().next.call({});
} catch (error) {
  console.log(error.name, error.message);
}

function* delegateArray() {
  yield* [1, 2];
}
const noThrow = delegateArray();
console.log(noThrow.next().value);
try {
  noThrow.throw("x");
} catch (error) {
  console.log(error.name, error.message, noThrow.next().done);
}

{
  console.log("block", local().next().value, (function* named() { yield named.name; })().next().value);
  function* local() { yield 23; }
}
console.log(typeof local);
