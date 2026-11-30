function inspect(read, view, allocate) {
  const computed = allocate();
  return [read(), view[1], computed];
}

function run(seed) {
  let value = { field: "held " + seed };
  const read = () => value.field;
  const buffer = new ArrayBuffer(32);
  const view = new Uint16Array(buffer, 8, 4);
  view[1] = 41000 + seed;
  return inspect(read, view, () => {
    let scratch = [];
    for (let index = 0; index < 1024; index++) {
      scratch.push("temporary " + index);
    }
    value = { field: "updated " + seed };
    return scratch.length;
  });
}

console.log(run(7).join(", "));
