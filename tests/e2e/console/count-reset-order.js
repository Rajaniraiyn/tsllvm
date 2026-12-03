// difftest: compare-merged-output
console.log("before");
console.count(7);
console.countReset(7);
console.error("error");
console.group();
console.count(7);
console.warn("warning");
console.countReset("absent");
console.groupEnd();
console.countReset("7");
console.count(7);
console.log("after");
console.group();
