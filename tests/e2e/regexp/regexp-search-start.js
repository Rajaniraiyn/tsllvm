function dynamic(source, flags) {
  return new RegExp(source, flags);
}

function show(pattern, input, lastIndex) {
  pattern.lastIndex = lastIndex;
  const match = pattern.exec(input);
  console.log(match === null ? null : match.index, pattern.lastIndex);
}

show(/^x/g, "x\nx", 2);
show(/^x|y/g, "zzxxy", 2);
show(/^x/gm, "z\nx", 0);
show(/(?m:^x)/g, "z\nx", 0);
show(/(?-m:^x)/gm, "z\nx", 0);
show(/(?:^x)+/g, "xxx", 0);
show(/^.$/gu, "😀", 1);

show(dynamic("^x", "g"), "x\nx", 2);
show(dynamic("^x|y", "g"), "zzxxy", 2);
show(dynamic("^x", "gm"), "z\nx", 0);
show(dynamic("(?m:^x)", "g"), "z\nx", 0);
show(dynamic("(?-m:^x)", "gm"), "z\nx", 0);
show(dynamic("(?:^x)+", "g"), "xxx", 0);
show(dynamic("^.$", "gu"), "😀", 1);
