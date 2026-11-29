import("./leaf.mjs").then(() => {
  console.log("cold");
  import("./leaf.mjs").then(() => console.log("warm"));
});
let index = 0;
function marker() {
  console.log(++index);
  if (index < 20) queueMicrotask(marker);
}
queueMicrotask(marker);
