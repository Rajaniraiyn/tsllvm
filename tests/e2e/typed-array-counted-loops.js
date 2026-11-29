function initialize(a) {
  for (let i = 0; i < 4; i++) a[i] = i;
}

function sum(a, start) {
  let total = start;
  for (let i = 0; i < 4; ++i) total += a[i];
  return total;
}

function fill(a) {
  for (let i = 0; i < 4; i++) a[i] = 1.25;
}

const buffer = new ArrayBuffer(48, { maxByteLength: 64 });
const view = new Float64Array(buffer, 8, 4);
const observer = new Float64Array(buffer);
initialize(view);
console.log(sum(view, 0), sum(view, "total:"), observer.join());
fill(view);
console.log(sum(view, 0), observer.join());

const short = new Float64Array(2);
initialize(short);
console.log(short.join(), Number.isNaN(sum(short, 0)));
const ordinary = { 0: 1, 1: 2, 2: 3, 3: 4 };
console.log(sum(ordinary, 0));
initialize(ordinary);
console.log(sum(ordinary, 0));
buffer.transfer();
console.log(Number.isNaN(sum(view, 0)));
