// Intercept application logs while retaining the original console function.
const original = console.log;
const messages = [];
function render() {
  console.log("render %s", "ready");
}
try {
  console.log = (...args) => {
    messages.push(args[0]);
    original("[ui] " + args[0], ...args.slice(1));
  };
  render();
} finally {
  console.log = original;
}
render();
console.log("captured:", messages.join(", "));
