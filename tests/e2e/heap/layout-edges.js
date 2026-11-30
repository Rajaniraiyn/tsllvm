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
