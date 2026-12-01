function printKeys(label, array) {
  console.log(label, Reflect.ownKeys(array).map(String).join("|"));
}

const packed = [10, 20, 30];
const first = Symbol("first");
const second = Symbol("second");
packed.z = true;
packed[first] = true;
packed["4294967295"] = true;
packed.a = true;
packed[second] = true;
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

function printSymbols(label, array) {
  console.log(label, Object.getOwnPropertySymbols(array).map(String).join("|"));
}

printSymbols("packed symbols", packed);
printSymbols("sparse symbols", sparse);
printSymbols("typed symbols", typed);
const proxy = new Proxy(packed, {
  ownKeys() {
    return [second, "length", first];
  },
});
printSymbols("proxy symbols", proxy);
