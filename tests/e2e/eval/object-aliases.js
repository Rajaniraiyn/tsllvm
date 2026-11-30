const handlers = {
  "run": eval,
  ["build"]: Function,
  generate: (function* () {}).constructor,
};
const copy = handlers;

function callMember() {
  const callerOnly = 20;
  return copy.run("typeof callerOnly");
}

function callDirect() {
  const { "run": eval } = copy;
  const callerOnly = 20;
  eval("var injected = callerOnly + 2");
  return injected;
}

const { "run": indirect, build: Build } = copy;
console.log(callMember(), callDirect(), indirect("20 + 3"));
console.log(new Build("return 24")(), copy.generate("yield 25")().next().value);

let reads = 0;
function replace() {
  Object.defineProperty(handlers, "run", {
    configurable: true,
    value(source) {
      return this === copy ? source : "wrong receiver";
    },
  });
}
Object.defineProperty(handlers, "run", {
  configurable: true,
  get() {
    reads++;
    return eval;
  },
});
console.log(copy.run("20 + 6", replace()), reads);
console.log(callMember(), reads);
