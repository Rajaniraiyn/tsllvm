// difftest: test262-host

const first = $262.createRealm();
const second = first.createRealm();
console.log(first.global !== second.global, first.global.$262 === first);
console.log(first.global.Object !== Object, first.global.Symbol.iterator === Symbol.iterator);
console.log(first.global.Symbol.for("shared") === Symbol.for("shared"));

const ForeignArray = first.global.Array;
const foreign = new ForeignArray(1, 2, 3);
console.log(foreign instanceof ForeignArray, foreign instanceof Array);
console.log(Array.prototype.slice.call(foreign) instanceof Array);
console.log(ForeignArray.prototype.slice.call([1, 2]) instanceof ForeignArray);
first.global.Array.prototype.value = "foreign";
console.log(foreign.value, [].value, second.global.Array.prototype.value);

const getPrototypeOf = first.global.Object.getPrototypeOf;
try {
  getPrototypeOf(null);
} catch (error) {
  console.log(error instanceof TypeError, error instanceof first.global.TypeError);
}

const newTarget = first.global.Object.bind(null);
const object = Reflect.construct(Object, [], newTarget);
console.log(Object.getPrototypeOf(object) === first.global.Object.prototype);
console.log(first.global.Promise !== Promise);
