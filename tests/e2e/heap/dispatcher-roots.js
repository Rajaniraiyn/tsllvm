function schedule(seed) {
  const payload = { text: "scheduled " + seed };
  queueMicrotask(() => console.log("microtask", payload.text));
  setImmediate((value) => console.log("immediate", value.text), payload);
}

schedule(21);
