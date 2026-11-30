function resource(name) {
  return { [Symbol.dispose]() { console.log(name); } };
}

async function lexicalScope() {
  using entry = resource("lexical resource");
  await new Promise(resolve => setImmediate(resolve));
}

lexicalScope().then(() => {
  const stack = new AsyncDisposableStack();
  stack.use(resource("pending resource"));
  stack.defer(() => new Promise(resolve => setImmediate(resolve)));
  return stack.disposeAsync();
}).then(() => console.log("settled"));
