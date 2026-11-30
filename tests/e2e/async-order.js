async function prefix(value) {
  console.log("prefix", value);
  try {
    return (await value) + 1;
  } finally {
    await 0;
    console.log("finally", value);
  }
}
const arrow = async (a = 2) => await a;
const holder = {
  value: 5,
  async getValue() {
    await null;
    return this.value;
  },
};
const result = prefix(3);
result.then(value => console.log("result", value));
arrow().then(value => console.log("arrow", value));
holder.getValue().then(value => console.log("method", value));
async function fail(a = (() => { throw 42; })()) {
  return a;
}
fail().catch(reason => console.log("parameter", reason));
const thenable = {
  get then() {
    console.log("then getter");
    return resolve => {
      console.log("then call");
      resolve(9);
      resolve(10);
      throw 11;
    };
  },
};
(async () => {
  console.log("before thenable");
  console.log("resolved", await thenable);
  try {
    await Promise.reject("rejected");
  } catch (e) {
    console.log("caught " + e);
  }
})();
const chain = Promise.resolve(0);
chain.then(() => {
  process.nextTick(() => console.log("nested tick"));
  queueMicrotask(() => console.log("nested job"));
  return chain;
}).then(() => console.log("adopted"));
process.nextTick(() => {
  console.log("tick");
  queueMicrotask(() => console.log("tick job"));
});
queueMicrotask(() => console.log("job"));
console.log("caller");
