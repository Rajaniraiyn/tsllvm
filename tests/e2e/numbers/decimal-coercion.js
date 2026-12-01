function coerce(value) {
  const number = +value;
  console.log(number, 1 / number);
}

for (const text of [
  "9007199254740993",
  "-.000e+1000000000000000000000000",
  "2.4703282292062328e-324",
  "1.000000000000000111022302462515654042363166809082031251",
  "0.123456789012345e-7",
  "1e-22",
  "1e22",
  "1e23",
]) {
  coerce(text);
}

console.log(Number("9007199254740995"), JSON.parse("1e-23"));
