const source = new Proxy(["value 1", "value 2"], {});
const helper = Iterator.from(source).map((value) => value.slice(6));
const matches = "match 3, match 4".matchAll(/match (\d)/g);
console.log(helper.next().value, matches.next().value[1]);
console.log(helper.next().value, matches.next().value[1]);
console.log(helper.next().done, matches.next().done);
