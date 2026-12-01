function read(object) {
  return object.value;
}

function write(object, value) {
  object.value = value;
}

const data = { value: 1 };
const accessor = {
  get value() { return 12; },
  set value(value) { console.log('setter', value); },
};
for (let i = 0; i < 4; i++) {
  const object = i === 2 ? accessor : data;
  write(object, i + 0.5);
  console.log(read(object));
}
