Error.stackTraceLimit = 3;

async function leaf() {
  await 0;
  return new Error("async").stack;
}

async function parent() {
  return await leaf();
}

async function fork() {
  const promise = leaf();
  promise.then(() => {});
  return await promise;
}

console.log(await parent());
console.log(await fork());
