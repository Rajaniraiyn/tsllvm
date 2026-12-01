let resume;
const pending = new Promise((resolve) => { resume = resolve; });

async function produce(value) {
  const data = { text: "awaited " + value };
  await pending;
  return data.text;
}

produce(6).then((result) => console.log(result));
pending.then(() => console.log("first"));
pending.then(() => console.log("second"));
setImmediate(() => {
  resume({ then(resolve) { resolve(); } });
  pending.then(() => console.log("late"));
});
