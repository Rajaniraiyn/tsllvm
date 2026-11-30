function simple() {
  try {
    throw 1;
  } catch (error) {
    console.log(eval("var error = 2; error"), error);
    console.log(eval("function error() { return 3; }; error"), error);
  }
  console.log(error());
}
simple();

function preserve() {
  var existing = "outside";
  try {
    throw "caught";
  } catch (existing) {
    eval('var existing = "updated";');
    console.log(existing);
  }
  console.log(existing);
}
preserve();

try {
  throw [1];
} catch ([destructured]) {
  try {
    eval('console.log("must stay unreachable"); var destructured = 4;');
  } catch (error) {
    console.log(error.name, error.message, destructured);
  }
}

function redefined() {
  function read() { return 1; }
  eval("var read = () => 2");
  console.log(read());
}
redefined();
