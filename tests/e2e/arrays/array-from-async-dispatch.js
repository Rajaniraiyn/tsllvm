const ArrayConstructor = [].constructor;
const fromAsync = ArrayConstructor.fromAsync;
ArrayConstructor.fromAsync = () => { throw "replaced"; };
const pending = fromAsync([3, 4], x => x * 2);
console.log("returned");
pending.then(result => console.log(result.join(",")));
