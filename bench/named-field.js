const record = { value: 0 };
for (let i = 0; i < 1000000; i++) {
  record.value = record.value + i * 0.5;
}
console.log(record.value);
