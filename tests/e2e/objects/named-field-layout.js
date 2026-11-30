function named(record) {
  return record.value;
}

function computed(record, key) {
  return record[key];
}

const record = { value: 1, other: 40 };
console.log(named(record), named(record), named({ value: 3, other: 4 }));
record.value = 2;
console.log(named(record));
record.value = -0;
console.log(1 / named(record), named(record));
record.value = 3.5;
console.log(named(record));
record.value = "wide";
console.log(named(record), computed(record, "other"));

Object.defineProperty(record, "value", {
  get() { return this.other + 1; },
});
console.log(named(record), named(record));
delete record.value;
Object.setPrototypeOf(record, {
  get value() { return this.other + 2; },
});
console.log(named(record), computed(record, "value"));
