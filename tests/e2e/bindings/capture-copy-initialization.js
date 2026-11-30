function stable(flag) {
  let value = flag ? 9 : 12;
  return () => () => value;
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
early();
mutable();
repeated();
