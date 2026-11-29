// A CLI that accepts one output mode and a variable number of files.
const args = process.argv.slice(2);
let mode = "text";
const files = [];
for (const arg of args) {
  if (arg.startsWith("--format=")) mode = arg.slice("--format=".length);
  else files.push(arg);
}
console.log(mode + ": " + files.join(", "));
