function compare(value, other, locales, options) {
  return value["localeCompare"](other, locales, options);
}

console.log(compare("ä", "z", "sv"));
console.log(compare("file2", "file10", "en-US", { numeric: true }));

const wrapped = new String("unused");
wrapped.toString = () => { console.log("receiver string"); return "file2"; };
const operand = { toString() { console.log("operand string"); return "file10"; } };
console.log(compare(wrapped, operand, "en-US-u-kn"));
wrapped["localeCompare"] = () => 17;
console.log(compare(wrapped, "z", "en-US"));

let method = (value) => { console.log("original", value); return 23; };
const custom = {
  get localeCompare() { console.log("lookup"); return method; },
};
function argument() {
  console.log("argument");
  method = () => 29;
  return "input";
}
function call(value) {
  return value.localeCompare(argument());
}
console.log(call(custom), call(custom));
method = (value) => { throw value; };
try {
  call(custom);
} catch (error) {
  console.log("caught", error === "input");
}
try {
  call(null);
} catch (error) {
  console.log(error.name, error.message);
}
