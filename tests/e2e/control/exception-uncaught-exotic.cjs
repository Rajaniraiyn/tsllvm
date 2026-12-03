// difftest: compare-stderr
const reason = new Map([
  ["set", new Set([3, 4])],
  ["bytes", new Uint8Array([1, 2])],
]);
reason[Symbol.for("nodejs.util.inspect.custom")] = function () {
  console.log("custom inspection");
  return "replacement";
};
throw reason;
