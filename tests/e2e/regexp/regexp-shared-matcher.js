function runtime(source, flags) {
  return new RegExp(source, flags);
}

function compare(literal, input) {
  console.log(JSON.stringify(literal.exec(input)));
  const generated = runtime(literal.source, literal.flags);
  console.log(JSON.stringify(generated.exec(input)));
}

compare(/(?<=([ab]{1,2}))(?<letter>c|d)\k<letter>/d, "xxabcdadd");
compare(/^[\q{abcd|ab}x]{1,2}d$/v, "ababd");
compare(/(?:(?<letter>a)|b)+(?=c)/d, "abc");
compare(/^(?:a|ab)+?b$/, "aab");
compare(/^(a?){2,4}b$/, "b");
compare(/^(😀)()$/du, "😀");
console.log(JSON.stringify(Array.from("😀a")));
