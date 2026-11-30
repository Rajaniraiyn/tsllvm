process.on("warning", warning => {
  console.log(warning.name, warning.message);
});
const exposed = require("./a.cjs");
console.log("restored", Object.getPrototypeOf(exposed) === Object.prototype);
