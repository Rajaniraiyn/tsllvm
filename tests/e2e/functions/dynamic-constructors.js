const constructorAlias = Function;
let indirect = constructorAlias;
const body = `return a + 2`;
const fromAlias = new indirect("a", body);
console.log(fromAlias(40), fromAlias.name, fromAlias.length);
console.log(Function.prototype.constructor("return typeof anonymous")());
console.log(globalThis["Function"]("return this === globalThis")());

function* generator() {}
async function asyncFunction() {}
async function* asyncGenerator() {}

var Generator = Object.getPrototypeOf(generator).constructor;
const Async = asyncFunction.constructor;
const AsyncGenerator = Object.getPrototypeOf(asyncGenerator)["constructor"];
const generate = Generator("a", "yield a; return a + 1");
const run = new Async("a", "return await a + 2");
const stream = new AsyncGenerator("a", "yield await a; return a + 3");

for (const fn of [generate, run, stream]) {
  console.log(fn.name, fn.length, JSON.stringify(fn.toString()));
}
for (const C of [Generator, Async, AsyncGenerator]) {
  const descriptor = Object.getOwnPropertyDescriptor(C.prototype, "constructor");
  console.log(C.name, C.length, Object.getPrototypeOf(C) === Function,
    descriptor.value === C, descriptor.writable, descriptor.enumerable, descriptor.configurable);
}

const iterator = generate(40);
console.log(iterator.next().value, iterator.next().value, iterator.next().done);
console.log(Generator()().next().done);

const proto = Object.getPrototypeOf(generator);
let gets = 0;
Object.defineProperty(proto, "constructor", {
  configurable: true,
  get() {
    gets++;
    return Generator;
  },
});
function replaceConstructor() {
  Object.defineProperty(proto, "constructor", {
    configurable: true,
    value: function (arg, source) {
      return this === generator ? arg + source : "wrong receiver";
    },
  });
}
console.log(generator.constructor(void replaceConstructor(), "yield 42")().next().value, gets);
console.log(generator.constructor("x", "yield 42"), gets);
console.log(Generator("yield 43")().next().value);

try {
  Async("return )");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Generator("yield", "");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Generator("a = yield 1", "");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  AsyncGenerator("await", "");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Async("a = await 1", "");
} catch (error) {
  console.log(error.name, error.message);
}

async function verifyAsync() {
  console.log(await run(40), await Async()());
  const iterator = stream(40);
  const first = await iterator.next();
  const second = await iterator.next();
  const empty = await AsyncGenerator()().next();
  console.log(first.value, first.done, second.value, second.done, empty.value, empty.done);
}
verifyAsync();
