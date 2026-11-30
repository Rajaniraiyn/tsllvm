// difftest: test262-host

const realm = $262.createRealm();
const other = $262.createRealm();
const evaluate = realm.evalScript;

console.log(evaluate("let count = 3; var exposed = 4; count + exposed"));
console.log(other.evalScript("let count = 3; var exposed = 4; count + exposed"));
console.log(evaluate("count += 2; count"), other.evalScript("count"));
console.log(realm.global.count, realm.global.exposed);
console.log(evaluate("delete exposed"));
console.log(evaluate("let owned = 11; eval('owned')"));

const read = evaluate("() => [count, this]");
const pair = read();
console.log(pair[0], pair[1] === realm.global, pair instanceof realm.global.Array);

try {
  evaluate("let count");
} catch (error) {
  console.log(error instanceof realm.global.SyntaxError);
}
try {
  evaluate("throw new TypeError('foreign')");
} catch (error) {
  console.log(error instanceof realm.global.TypeError, error.message);
}

console.log($262.evalScript("this") === globalThis);
realm.evalScript = () => "replacement";
console.log(realm.evalScript("count"));
