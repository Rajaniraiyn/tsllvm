function graph() {
  const node = { number: 1.25 };
  const data = [() => node, { ignored: true }, node];
  delete data[1];
  node.data = data;
  Object.defineProperty(node, "size", {
    get() {
      return this.data.length;
    },
  });
  for (let index = 0; index < 24; index++) {
    node["field" + index] = { index };
  }
  return node;
}

const root = graph();
console.log(root.data[0]() === root, 1 in root.data, root.data[2] === root);
console.log(root.number, root.size, root.field23.index);

const shaped = { peer: "before", count: 1 };
shaped.peer = shaped;
shaped.count = 1.5;

function ownValue(object) {
  return object.value;
}
let sum = ownValue({ value: 1 });
for (let index = 0; index < 200; index++) {
  const key = "key" + index;
  const temporary = { [key]: index };
  sum += ownValue(temporary) === undefined ? temporary[key] : -1000;
}
console.log(sum, ownValue({ value: 2 }));

setImmediate(() => console.log(shaped.peer === shaped, shaped.count));
