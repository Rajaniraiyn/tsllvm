async function* read() {
  try {
    yield "first";
  } catch (reason) {
    yield "caught " + reason;
  }
}

async function marker() {
  await 0;
  console.log("await");
}

const iterator = read();
iterator.next().then(result => console.log(result.value, result.done));
iterator.return(Promise.reject("return")).then(result => console.log(result.value, result.done));
iterator.next().then(result => console.log(result.value, result.done));
marker();
queueMicrotask(() => console.log("microtask"));
