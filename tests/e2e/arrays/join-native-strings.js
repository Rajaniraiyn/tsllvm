console.log(["a", , "b"].join(), new Uint8Array([1, 2]).join());
console.log(["a", "b"].join({ toString() { return "|"; } }));

const array = [1];
array.join = function () {
  return "custom";
};
console.log(array.toString());
