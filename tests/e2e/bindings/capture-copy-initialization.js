function stable(flag) {
  let value = flag ? 9 : 12;
  return () => () => value;
}

function parameter(value) {
  return () => value;
}

function stableCatch() {
  let initialized = 1;
  return () => {
    try {
      initialized;
      throw 2;
    } catch (value) {
      console.log(value);
    }
  };
}

function early() {
  const read = () => value;
  try {
    read();
  } catch (error) {
    console.log(error.name);
  }
  let value = "ready";
  const late = () => value;
  console.log(read(), late());
}

function mutable() {
  let value = 7;
  const read = () => value;
  const write = () => ++value;
  console.log(read(), write(), read());
}

function repeated() {
  const readers = [];
  for (let i = 0; i < 3; i++) {
    let value = i;
    readers.push(() => value);
  }
  console.log(readers[0](), readers[1](), readers[2]());
}

console.log(stable(true)()(), stable(false)()());
console.log(parameter("parameter")(), parameter(undefined)());
stableCatch()();
early();
mutable();
repeated();
