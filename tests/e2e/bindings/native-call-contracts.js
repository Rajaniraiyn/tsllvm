function box(value) {
  return value;
}

function text(value) {
  if (value) return value;
  return 'empty';
}

function flag(value) {
  if (value) return false;
  throw 'unexpected flag';
}

console.log(box(7), box('seven'));
console.log(text('abc'), text(''), flag(true));
