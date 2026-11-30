function resource(label) {
  return { [Symbol.dispose]() { console.log("dispose", label); } };
}

let index = 0;
for (using lifetime = resource("whole loop"); index < 2; ++index) {
  console.log("classic", index);
  if (index === 0) continue;
  break;
}

index = 0;
for (using item of [resource(0), resource(1), resource(2)]) {
  console.log("iteration", index);
  if (index++ === 0) continue;
  break;
}

const iterable = {
  [Symbol.iterator]() {
    return {
      next() {
        return { done: false, value: { [Symbol.dispose]() { console.log("cleanup throws"); throw "dispose"; } } };
      },
      return() { console.log("close after cleanup"); throw "close"; },
    };
  },
};
try {
  for (using item of iterable) break;
} catch (error) { console.log(error === "dispose"); }

async function run() {
  for await (using item of [resource("async 0"), resource("async 1")]) {
    console.log("async body");
  }
}
run().then(() => console.log("async done"));
