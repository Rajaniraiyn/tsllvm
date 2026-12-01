function printKeys(label, array) {
  console.log(label, Reflect.ownKeys(array).map(String).join("|"));
}

const packed = [10, 20, 30];
packed.z = true;
packed[Symbol("first")] = true;
packed["4294967295"] = true;
packed.a = true;
packed[Symbol("second")] = true;
printKeys("packed", packed);

const sparse = [];
sparse[100000] = true;
sparse.z = true;
sparse[3] = true;
sparse[Symbol("third")] = true;
printKeys("sparse", sparse);

const typed = new Uint8Array([10, 20]);
typed[Symbol("fourth")] = true;
typed["01"] = true;
typed.a = true;
printKeys("typed", typed);
