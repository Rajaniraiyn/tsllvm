interface Row {
  label: string;
  readonly value: number;
}

class Sample {
  id: number = 1;
  value: number = 12;
}

function read(row: Row, update: () => void) {
  const first = row.value;
  update();
  return first + row.value;
}

function difference(sample: Sample, offset: number) {
  return sample.value - offset;
}

const original = { label: "row", value: 2 };
const reordered = { value: 6, label: "other" };
const accessor = {
  get value() {
    console.log("getter");
    return 7;
  },
};
const asserted = { label: "literal", value: 10 } as const;

console.log(read(original, () => { original.value = 4; }));
console.log(read(Object.freeze(original), () => {}));
console.log(read(reordered, () => {}));
console.log(read(accessor as unknown as Row, () => {}));
console.log(difference(new Sample(), 2));
console.log(difference({ value: "9" } as unknown as Sample, 2));
console.log(asserted.value);
(asserted as unknown as { value: number }).value = 11;
console.log(asserted.value);
