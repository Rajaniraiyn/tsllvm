const retained = [];
for (let i = 0; i < 4096; ++i) {
  const value = { index: i };
  value.self = value;
  retained.push(value);
}
globalThis.heapCensusControl = retained;
console.log(retained.length, retained[1024].self.index);
