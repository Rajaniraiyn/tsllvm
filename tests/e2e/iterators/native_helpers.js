const source = [2, 4, 6, 8].values();
console.log(Iterator.from(source) === source, source instanceof Iterator);
console.log('' + source.map((value, index) => value + index)
  .filter((value) => value % 2 === 0).take(2).toArray());
console.log('' + Iterator.from('a🎉b').drop(1).flatMap((value) => [value, value]).toArray());
console.log(Iterator.from([2, 3, 5]).reduce((sum, value, index) => sum + value * index));
console.log(Iterator.from([2, 4]).some((value) => value === 4));
console.log(Iterator.from([2, 4]).every((value) => value % 2 === 0));
console.log(Iterator.from([2, 4]).find((value) => value > 2));
let visited = '';
Iterator.from([2, 4]).forEach((value, index) => { visited += value + ':' + index + ';'; });
console.log(visited);
console.log('' + Iterator.concat([1, 2], [], new Set([3])).toArray());

let closed = 0;
let index = 0;
const bare = {
  next() { return { value: index++, done: false }; },
  return() { closed++; return {}; },
};
const wrapped = Iterator.from(bare);
console.log(wrapped.next().value, wrapped instanceof Iterator);
const first = wrapped.take(1);
console.log(first.next().value, first.next().done, closed);
try {
  wrapped.map(() => { throw 'callback'; }).next();
} catch (error) {
  console.log(error === 'callback', closed);
}
try {
  wrapped.drop(-1);
} catch (error) {
  console.log(error.name, closed);
}

const original = Iterator.prototype.map;
Iterator.prototype.map = function (mapper) {
  console.log('wrapped map', this instanceof Iterator);
  return original.call(this, mapper);
};
console.log('' + [2, 3].values().map((value) => value * 10).toArray());
Iterator.prototype.map = original;
class Derived extends Iterator {}
console.log(new Derived() instanceof Iterator);
