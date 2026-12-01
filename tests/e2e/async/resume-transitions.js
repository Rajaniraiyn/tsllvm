let iterator;
function plainResult(value) {
  return value + 4;
}

function* syncSteps() {
  try {
    iterator.next();
  } catch (error) {
    console.log("reentry", error.name);
  }
  try {
    yield "sync";
  } finally {
    console.log("sync finally");
  }
}
iterator = syncSteps();
console.log("plain result", plainResult(3));
console.log(iterator.next().value);
try {
  iterator.throw(undefined);
} catch (error) {
  console.log("sync throw", error === undefined, iterator.next().done);
}

async function asyncSteps() {
  try {
    await Promise.reject(undefined);
  } catch (error) {
    console.log("await throw", error === undefined);
    return 1;
  } finally {
    await 0;
    console.log("async finally");
  }
}

async function* asyncGeneratorSteps() {
  try {
    yield await 2;
  } finally {
    yield await 3;
  }
}

async function run() {
  console.log("async result", await asyncSteps());
  const generator = asyncGeneratorSteps();
  const first = generator.next();
  const stop = generator.return(4);
  const last = generator.next();
  for (const request of [first, stop, last]) {
    const item = await request;
    console.log("async generator", item.value, item.done);
  }
  console.log("closed", (await generator.next()).done);
}
run();
