try {
  require("./child.cjs");
} catch (error) {
  console.log(error.name, error.code, error.requireStack.length);
  console.log(error.requireStack[0] === __dirname + "/child.cjs", error.requireStack[1] === __filename);
  const expected = "Cannot find module './absent.cjs'\nRequire stack:\n- " +
    __dirname + "/child.cjs\n- " + __filename;
  console.log(error.message === expected);
}

function check(value) {
  try {
    require(value);
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}
check(undefined);
check(null);
check(-0);
check(22n);
check(Symbol("test"));
check(false);
check({});
check([]);
check(function named() {});
check("");
