console.log("before");
(async () => {
  console.log("prefix");
  await 1;
  console.log("first");
  await null;
  console.log("second");
})();
console.log("caller suffix");
