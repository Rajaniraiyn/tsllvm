async function add(a: number, b: number): number {
  return a + b;
}
function dbl(x: number): number {
  return x * 2;
}
let p = add(20, 22);
console.log(p);
console.log(await p);
let q = Promise.resolve(21).then(dbl);
console.log(await q);
function bg(): number {
  console.log("microtask");
  return 0;
}
queueMicrotask(bg);
console.log("sync");
function tick(): number {
  console.log("timer");
  return 0;
}
setTimeout(tick, 5);
console.log("sync2");
