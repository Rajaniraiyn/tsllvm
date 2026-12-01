function add(a, b) {
  return a + b;
}

const bound = add.bind(null, 4);
const proxy = new Proxy(add, {});
const { revoke } = Proxy.revocable({}, {});
let resolver;
new Promise(resolve => { resolver = resolve; });

console.log(bound.name, bound(7));
console.log(String(bound));
console.log(String(proxy));
console.log(String(revoke));
console.log(String(resolver));
