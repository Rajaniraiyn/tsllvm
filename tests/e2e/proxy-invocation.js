function Target(a, b) {
  this.sum = a + b;
}
const trace = [];
const proxy = new Proxy(Target, {
  apply(t, receiver, args) {
    trace.push("apply:" + (this === handler) + ":" + args.join(","));
    return Reflect.apply(t, receiver, args);
  },
  construct(t, args, newTarget) {
    trace.push("construct:" + (newTarget === proxy) + ":" + args.join(","));
    return Reflect.construct(t, args, newTarget);
  },
});
const handler = {
  apply(t, receiver, args) {
    trace.push("handler:" + (this === handler));
    return Reflect.apply(t, receiver, args);
  },
};
const wrapped = new Proxy(proxy, handler);
const obj = {};
wrapped.call(obj, 2, 3);
console.log(obj.sum, trace.join(" "));
trace.length = 0;
const bound = proxy.bind(obj, 4);
bound(8);
const built = new bound(6);
console.log(obj.sum, built.sum, built instanceof Target, trace.join(" "));
trace.length = 0;
function Other() {}
const different = Reflect.construct(proxy, [5, 2], Other);
console.log(different.sum, different instanceof Other, trace.join(" "));

const onlyCallable = new Proxy(x => x + 1, {});
console.log(typeof onlyCallable, onlyCallable(7), Target.toString.call(onlyCallable));
const revocable = Proxy.revocable(Target, {});
console.log(Proxy.name, Proxy.length, Object.hasOwn(Proxy, "prototype"), Proxy.revocable.length);
revocable.revoke();
revocable.revoke();
function message(run) {
  try { run(); } catch (err) { console.log(err.name, err.message); }
}
console.log(typeof revocable.proxy, revocable.proxy);
message(() => revocable.proxy());
message(() => new revocable.proxy());
message(() => Array.isArray(revocable.proxy));
message(() => Object.prototype.toString.call(revocable.proxy));
message(() => Proxy({}, {}));
message(() => new Proxy({}, 1));

const reentrant = Proxy.revocable({ x: 42 }, {
  get get() {
    reentrant.revoke();
    return null;
  },
});
console.log(reentrant.proxy.x);
message(() => reentrant.proxy.x);

const printable = new Proxy({ value: 7 }, {
  get() { throw new Error("inspect called get"); },
  ownKeys() { throw new Error("inspect called ownKeys"); },
  getPrototypeOf() { throw new Error("inspect called getPrototypeOf"); },
});
console.log(printable, { printable });
console.log("%O", new Proxy(printable, {}));
console.log("%o", new Proxy({ a: 1 }, {}));

const cyclic = {};
const printedCycle = new Proxy(cyclic, {});
cyclic.self = printedCycle;
console.log(printedCycle);
