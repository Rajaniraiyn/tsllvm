function wrapped(value) {
  return () => { throw value; };
}

const raise = wrapped("indirect");
try {
  raise();
} catch (e) {
  console.log(e);
}

let first;
let second;
for (let i = 0; i < 2; i++) {
  try {
    throw i;
  } catch (e) {
    const read = () => e;
    e = i + 10;
    if (i === 0) first = read;
    else second = read;
  }
}
console.log(first(), second());

try {
  const value = 1;
  value();
} catch (e) {
  console.log(typeof e);
}

const callback = () => 3;
try {
  throw callback;
} catch (caught) {
  console.log(typeof caught, caught === callback, caught());
}
