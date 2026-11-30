// difftest: test262-host

const foreign = $262.createRealm().global;
const newTarget = foreign.Object.bind(null);

console.log(Reflect.construct(Array, [1, 2], newTarget) instanceof foreign.Array);
console.log(Reflect.construct(Date, [0], newTarget) instanceof foreign.Date);
console.log(Reflect.construct(Map, [], newTarget) instanceof foreign.Map);
console.log(Reflect.construct(ArrayBuffer, [4], newTarget) instanceof foreign.ArrayBuffer);
console.log(Reflect.construct(Uint8Array, [4], newTarget) instanceof foreign.Uint8Array);
console.log(Reflect.construct(RegExp, [], newTarget) instanceof foreign.RegExp);
console.log(Reflect.construct(Promise, [resolve => resolve(1)], newTarget) instanceof foreign.Promise);
console.log(Reflect.construct(Function, [], newTarget) instanceof foreign.Function);

const proxy = Proxy.revocable(newTarget, {
  get(target, key, receiver) {
    if (key === "prototype") proxy.revoke();
    return Reflect.get(target, key, receiver);
  },
});
try {
  Reflect.construct(Array, [], proxy.proxy);
} catch (error) {
  console.log(error instanceof TypeError, error instanceof foreign.TypeError);
}
