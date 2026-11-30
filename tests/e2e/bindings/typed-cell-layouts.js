function cells() {
  let count = 0;
  let decimal = -0;
  let valid = false;
  let label = "";
  const read = () => [count, 1 / decimal, valid, label];
  const write = () => {
    count = -7;
    decimal = NaN;
    valid = true;
    label = "😀";
  };
  console.log(read());
  write();
  console.log(read());
}

function mapped(value) {
  const read = () => value;
  arguments[0] = "mapped";
  return read();
}

cells();
console.log(mapped(1));
