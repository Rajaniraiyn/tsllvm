const object = {};
const symbol = Symbol("key");
const registered = Symbol.for("key");
const map = new WeakMap([[object, 1], [symbol, 2]]);
const set = new WeakSet([object, symbol, Symbol.iterator]);
console.log(map.get(object), map.get(symbol), map.has({}), set.has(Symbol.iterator));
console.log(map.delete(registered), set.has(1), map.get(1), set.delete(object), set.delete(object));
console.log(new WeakRef(object).deref() === object, new WeakRef(symbol).deref() === symbol);
console.log(map.getOrInsert(symbol, 3), map.getOrInsertComputed(object, () => 5));

const registry = new FinalizationRegistry(() => { console.log("unexpected cleanup"); });
const token = {};
registry.register(object, symbol, token);
registry.register(symbol, "holding", token);
registry.register(object, 3);
console.log(registry.unregister(token), registry.unregister(token), registry.unregister(object));
registry.register(object, null, symbol);
console.log(registry.unregister(symbol));

for (const invalid of [1, null, undefined, registered]) {
  try { map.set(invalid, 1); } catch (e) { console.log(e.name, e.message); }
  try { set.add(invalid); } catch (e) { console.log(e.name, e.message); }
  try { new WeakRef(invalid); } catch (e) { console.log(e.name, e.message); }
  try { registry.register(invalid, 0); } catch (e) { console.log(e.name, e.message); }
  try { registry.unregister(invalid); } catch (e) { console.log(e.name, e.message); }
}
try { registry.register(object, object); } catch (e) { console.log(e.name, e.message); }
try { registry.register(object, "holdings", registered); } catch (e) { console.log(e.name, e.message); }
try { new FinalizationRegistry(null); } catch (e) { console.log(e.name, e.message); }
try { WeakRef.prototype.deref.call(object); } catch (e) { console.log(e.name, e.message); }
console.log(map, set, new WeakRef(object), registry);
