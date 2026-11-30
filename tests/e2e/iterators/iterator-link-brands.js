const source = {
  next() { return { done: false, value: 42 }; },
  return() { return { done: true }; },
};
const wrapped = Iterator.from(source);
source.next = () => ({ done: true });
console.log(wrapped.next().value, wrapped.return().done);

try {
  wrapped.next.call({});
} catch (error) {
  console.log(error.name);
}

class ThrowingIterator extends Iterator {
  next() {
    return {
      done: false,
      get value() { throw "value getter"; },
    };
  }
}
for (const count of [0, 1]) {
  try {
    new ThrowingIterator().drop(count).next();
  } catch (error) {
    console.log(error === "value getter");
  }
}
