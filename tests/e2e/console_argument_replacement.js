const original = console.log;
function replace() {
  console.log = text => original("new", text);
  return "old";
}
console.log(replace());
console.log("later");
