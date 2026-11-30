function append(value) {
  return "é" + value;
}

function compare(value) {
  console.log(value < "2", value <= "2", "2" > value, "2" >= value);
}

const coerced = {
  [Symbol.toPrimitive](hint) {
    console.log("coercion", hint);
    return hint === "default" ? "!" : 10;
  },
};

console.log(append("x"), append(3), append(4n), append(""));
console.log(append(coerced));
compare("10");
compare(10);
compare("2");
compare(coerced);

function joinAndCompare(value) {
  const joined = "" + value;
  console.log(joined.length, joined.charCodeAt(0), joined < "\uE000");
}
joinAndCompare("😀");
joinAndCompare("\uD800");

try {
  append(Symbol("x"));
} catch (failure) {
  console.log(failure.name);
}
