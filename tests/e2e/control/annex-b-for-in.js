function initialize() {
  console.log("initialize");
  return "before";
}

for (var key = initialize() in (console.log(key), { first: 1, second: 2 })) {
  console.log("key", key);
}
console.log("after", key);

for (var named = function () {} in null) {
  console.log("unexpected key");
}
console.log("anonymous name", named.name);
