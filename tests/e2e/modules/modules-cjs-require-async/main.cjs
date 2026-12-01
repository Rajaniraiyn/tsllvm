try {
  require("./bridge.mjs");
} catch (error) {
  console.log(error.code);
}
console.log(require("./sync.mjs").value);
