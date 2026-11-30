const outer = "outer";

function nested(run, parameter) {
  const before = typeof fresh;
  const inside = eval(`
    const source = "var fresh = 23; parameter += 2";
    if (run) eval(source);
    [typeof fresh, parameter];
  `);
  const read = () => typeof fresh === "undefined" ? null : fresh;
  const shadowed = eval("eval('var outer = 7; outer')");
  const after = [read(), outer];
  const removed = eval("eval('var outer; delete outer; outer')");
  return [before, inside, after, parameter, shadowed, removed, outer];
}
console.log(nested(true, 8));
console.log(nested(false, 8));

function conflicts() {
  let local = 1;
  try {
    eval("eval('var local = 2')");
  } catch (error) {
    console.log(error.name, error.message, local);
  }
  try {
    eval("let inner = 3; eval('var inner = 4')");
  } catch (error) {
    console.log(error.name, error.message);
  }
}
conflicts();

function shadowOuter() {
  let fresh = 11;
  return function () {
    const result = eval("eval('var fresh = 15; const read = () => fresh; read')");
    return [result(), fresh];
  };
}
console.log(shadowOuter()());

function catchBinding() {
  try {
    throw 3;
  } catch (caught) {
    eval("eval('var caught = 6')");
    console.log(caught);
  }
  console.log(caught);
}
catchBinding();

function deep() {
  eval(`eval("eval(...['var deepValue = 10'])")`);
  return deepValue;
}
console.log(deep());

function captureSource() {
  const source = "var captured = " + `33`;
  eval(`eval("eval(source)")`);
  return captured;
}
console.log(captureSource());

function shadowSource() {
  const source = "var original = 9";
  eval(`{ const source = "var inner = 17"; eval("eval(source)"); }`);
  return [typeof original, inner];
}
console.log(shadowSource());

function changedSource() {
  let source = "var unobserved = 42";
  source = 29;
  return [eval("eval(source)"), typeof unobserved];
}
console.log(changedSource());

function borrowedAlias() {
  const run = eval;
  const Make = Object.getPrototypeOf(function* () {}).constructor;
  const code = "yield 71";
  return eval("[run('27'), Make(code)().next().value]");
}
console.log(borrowedAlias());

const realm = eval;
realm("eval('var nestedRealm = 42')");
console.log(globalThis.nestedRealm, delete globalThis.nestedRealm);
