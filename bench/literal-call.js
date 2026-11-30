let state = 123456789;
for (let i = 0; i < 1000000; i++) {
  state = ((value, index) => (value * 1664525 + index) >>> 0)(state, i);
}
console.log(state);
