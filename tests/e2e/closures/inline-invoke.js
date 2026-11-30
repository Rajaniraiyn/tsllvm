function callMethod(object, value) {
  return object.run(value);
}

const target = {
  offset: 9,
  run(value) {
    if (value < 0) throw value;
    return this.offset + value;
  },
};

console.log(callMethod(target, 3));
try {
  callMethod(target, -2);
} catch (reason) {
  console.log(reason === -2);
}

target.run = 42;
try {
  callMethod(target, 3);
} catch (error) {
  console.log(error.name, error.message);
}
