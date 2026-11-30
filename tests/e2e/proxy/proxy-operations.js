const token = Symbol("token");
const target = { a: 1, b: 2, [token]: 3 };
const trace = [];
const handler = {
  ownKeys(t) {
    trace.push("keys");
    return [token, "b", "a"];
  },
  getOwnPropertyDescriptor(t, k) {
    trace.push("desc:" + String(k));
    return Reflect.getOwnPropertyDescriptor(t, k);
  },
  get(t, k, r) {
    trace.push("get:" + String(k));
    return Reflect.get(t, k, r);
  },
  set(t, k, v, r) {
    trace.push("set:" + String(k));
    return Reflect.set(t, k, v, r);
  },
  defineProperty(t, k, d) {
    trace.push("define:" + String(k) + ":" + Reflect.ownKeys(d).join(","));
    return Reflect.defineProperty(t, k, d);
  },
  has(t, k) {
    trace.push("has:" + String(k));
    return Reflect.has(t, k);
  },
  deleteProperty(t, k) {
    trace.push("delete:" + String(k));
    return Reflect.deleteProperty(t, k);
  },
  getPrototypeOf(t) {
    trace.push("getPrototype");
    return Reflect.getPrototypeOf(t);
  },
  setPrototypeOf(t, proto) {
    trace.push("setPrototype");
    return Reflect.setPrototypeOf(t, proto);
  },
  preventExtensions(t) {
    trace.push("preventExtensions");
    return Reflect.preventExtensions(t);
  },
  isExtensible(t) {
    trace.push("isExtensible");
    return Reflect.isExtensible(t);
  },
};
const proxy = new Proxy(target, handler);
function report(...values) {
  console.log(...values, trace.join(" "));
  trace.length = 0;
}

report(proxy.a, "a" in proxy, proxy[token]);
proxy.a = 10;
report(target.a);
report(Reflect.defineProperty(proxy, "a", { value: 4, enumerable: true }));
report(Reflect.ownKeys(proxy).map(String).join(","));
report(Object.getOwnPropertyNames(proxy).join(","), Object.getOwnPropertySymbols(proxy)[0] === token);
report(Object.keys(proxy).join(","), Object.entries(proxy).map(kv => kv.join("=")).join(","));
report(JSON.stringify(proxy), Object.hasOwn(proxy, "b"));
const assigned = Object.assign({}, proxy);
report(assigned.a, assigned[token]);
const spread = { ...proxy };
report(spread.b, spread[token]);
const keys = [];
for (const k in proxy) keys.push(k);
report(keys.join(","));

const proto = { get inherited() { return this.a + 1; } };
report(Reflect.setPrototypeOf(proxy, proto), Object.getPrototypeOf(proxy) === proto);
const inheritor = Object.create(proxy);
inheritor.a = 20;
report(inheritor.inherited, "b" in inheritor, target.a);
report(delete proxy.b, Object.isExtensible(proxy), Reflect.preventExtensions(proxy), Object.isExtensible(proxy));

const array = new Proxy([1, , 3], {
  has(t, k) {
    trace.push("has:" + String(k));
    return Reflect.has(t, k);
  },
  get(t, k, r) {
    trace.push("get:" + String(k));
    return Reflect.get(t, k, r);
  },
});
report(Array.isArray(array), array.map(x => x * 2).join(","), JSON.stringify(array));
