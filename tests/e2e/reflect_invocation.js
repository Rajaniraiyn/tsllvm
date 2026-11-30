"use strict";

function add(a, b) { return this.base + a + b; }
const receiver = { base: 10 };
const trace = [];
const list = {
  get length() { trace.push("length"); return 2.5; },
  get 0() { trace.push("first"); return 3; },
  get 1() { trace.push("second"); return 4; },
  get 2() { trace.push("unused"); return 5; },
};
console.log(Reflect.apply(add, receiver, list), trace.join(","));
console.log(add.apply(receiver, [1, 2]), add.call(receiver, 3, 4));
console.log((function () { return arguments.length; }).apply(null, null));

function Target(a, b) {
  this.sum = a + b;
  this.target = new.target;
}
function Alternate() {}
const result = Reflect.construct(Target, [1, 2], Alternate);
console.log(result.sum, result.target === Alternate, Reflect.getPrototypeOf(result) === Alternate.prototype);
const normal = Reflect.construct(Target, list);
console.log(normal.sum, normal instanceof Target, normal.target === Target);

const bound = Target.bind({ sum: -1 }, 5);
const instance = new bound(6);
const alternateInstance = Reflect.construct(bound, [7], Alternate);
console.log(bound.name, bound.length, Reflect.ownKeys(bound));
console.log(instance.sum, instance.target === Target, instance instanceof bound);
console.log(alternateInstance.sum, alternateInstance.target === Alternate);
const boundAdd = add.bind(receiver, 8);
console.log(boundAdd(9), boundAdd.call({ base: 100 }, 9), boundAdd.toString());

const arrow = () => 0;
try { Reflect.construct(arrow, list); } catch (error) { console.log(error.name); }
try { Reflect.construct(Target, list, undefined); } catch (error) { console.log(error.message); }
try { Reflect.apply(42, null, list); } catch (error) { console.log(error.message); }
try { Reflect.apply(add, receiver, null); } catch (error) { console.log(error.message); }
try { Reflect.apply(add, receiver, { length: Infinity }); } catch (error) { console.log(error.message); }
try { Reflect.apply(add, receiver, { get length() { throw "length error"; } }); }
catch (error) { console.log(String(error)); }
console.log(trace.join(","));
