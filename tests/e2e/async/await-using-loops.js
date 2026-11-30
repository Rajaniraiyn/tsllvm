function resource(name) {
  return {
    async [Symbol.asyncDispose]() {
      console.log("dispose begin", name);
      await 0;
      console.log("dispose end", name);
    },
  };
}

async function classic() {
  let count = 0;
  for (await using item = resource("classic"); count < 2; count++) {
    console.log("classic body", count);
    if (count === 0) continue;
    break;
  }
  console.log("classic done");
}

function* source() {
  try {
    yield resource("first");
    yield resource("second");
    yield resource("unused");
  } finally {
    console.log("iterator closed");
  }
}

async function iterator() {
  let count = 0;
  outer: for (await using item of source()) {
    if (++count === 1) continue outer;
    break outer;
  }
  for await (await using item of [resource("async iterator")]) {
    console.log("async iterator body");
  }
  console.log("iterators done");
}

classic().then(iterator);
