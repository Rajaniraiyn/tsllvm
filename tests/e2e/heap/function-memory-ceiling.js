function churn(iterations) {
  let total = 0;
  for (let index = 0; index < iterations; index++) {
    const value = { data: new ArrayBuffer(4096), label: "iteration " + index };
    total += value.data.byteLength + value.label.length;
  }
  return total;
}

function run(iterations) {
  const key = { marker: "key" };
  const map = new WeakMap();
  map.set(key, { marker: "value" });
  const total = churn(iterations);
  console.log(key.marker, map.get(key).marker, total);
}

const scale = process.argv[2];
run(scale === "10x" ? 30_000 : scale === "1x" ? 3_000 : 16);
