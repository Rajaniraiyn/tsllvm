const filename = require.resolve("./child.cjs");

for (const failAt of [1, 2, 0]) {
  delete require.cache[filename];
  module.failAt = failAt;
  try {
    console.log("required", require("./child.cjs"));
  } catch (error) {
    console.log("caught getter failure", error === "getter failed");
  }
  console.log("cached", Object.hasOwn(require.cache, filename));
  if (Object.hasOwn(require.cache, filename)) {
    console.log("again", require("./child.cjs"));
  }
}
