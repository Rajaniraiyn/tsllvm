// difftest: test262-host

function collect() {
  if (typeof $262.gc === "function") $262.gc();
}

function resource(name) {
  return { [Symbol.dispose]() { console.log(name); } };
}

function lexicalScope() {
  using entry = resource("lexical resource");
  collect();
}
lexicalScope();

const stack = new AsyncDisposableStack();
let resume;
stack.use(resource("pending resource"));
stack.defer(() => new Promise(resolve => { resume = resolve; }));
const pending = stack.disposeAsync();
collect();
resume();
pending.then(() => console.log("settled"));
