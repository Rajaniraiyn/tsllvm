function show(flag) {
  console.log(typeof selected);
  const before = () => selected;
  if (flag) function selected() { return "then"; }
  else function selected() { return "else"; }
  console.log(selected(), before() === selected, selected.toString().startsWith("function selected"));
}
show(true);
show(false);

function parameter(choice) {
  if (true) function choice() { return "branch"; }
  console.log(choice);
}
parameter("argument");

function nested(outer, inner) {
  if (outer)
    if (inner) function found() { return 2; }
    else function found() { return 3; }
  console.log(found === undefined ? "missing" : found());
}
nested(false, true);
nested(true, true);
nested(true, false);

if (true) function escaped() { return 4; }
console.log(escaped());

function existing(flag) {
  if (flag) {
    function alreadyDeclared() { return "block declaration"; }
  }
  const before = alreadyDeclared;
  var alreadyDeclared = "var initializer";
  console.log(before === undefined ? "undefined" : before(), alreadyDeclared);
}
existing(true);
existing(false);
