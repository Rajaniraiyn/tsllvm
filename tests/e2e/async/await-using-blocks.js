async function mixed() {
  {
    using first = { [Symbol.dispose]() { console.log("sync"); } };
    await using absent = null;
    console.log("mixed body");
    queueMicrotask(() => console.log("mixed checkpoint"));
  }
  console.log("mixed done");
}

async function failing() {
  try {
    await using original = {
      [Symbol.asyncDispose]() {
        console.log("async");
        return Promise.reject("async");
      },
    };
    await using fallback = {
      [Symbol.dispose]() {
        console.log("fallback");
        throw "fallback";
      },
    };
    queueMicrotask(() => console.log("failure checkpoint"));
    throw "body";
  } catch (error) {
    console.log(error.name, error.error, error.suppressed.error, error.suppressed.suppressed);
  }
}

async function early() {
  await using empty = undefined;
  await using fallback = {
    [Symbol.dispose]() {
      console.log("ignored fallback result");
      return {
        get then() {
          console.log("unexpected then lookup");
        },
      };
    },
  };
  return "return";
}

async function overwritten() {
  try {
    await using resource = null;
    resource = 1;
  } catch (error) {
    console.log(error.name);
  }
}

mixed().then(failing).then(early).then(value => {
  console.log(value);
  return overwritten();
});
