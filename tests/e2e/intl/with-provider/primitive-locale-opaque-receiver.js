function upper(receiver, suffix) {
  return receiver["toLocaleUpper" + suffix]("tr");
}
console.log(upper("i", "Case"));

function reflected(receiver, suffix) {
  const get = Reflect.get;
  const prototype = Object.getPrototypeOf(receiver);
  return get(prototype, "toLocaleUpper" + suffix).call(receiver, "tr");
}
console.log(reflected("i", "Case"));
