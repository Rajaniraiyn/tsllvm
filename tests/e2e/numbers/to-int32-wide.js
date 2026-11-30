function printLowWord(value) {
  console.log(value | 0, value >>> 0, ~value);
}

printLowWord(-0);
printLowWord(-4294967297.75);
printLowWord(4294967297.75);
printLowWord(2 ** 63 - 1024);
printLowWord(-(2 ** 63 - 1024));
printLowWord(2 ** 63 + 2048);
printLowWord(-(2 ** 63 + 2048));
printLowWord(2 ** 83 + 2 ** 31);
printLowWord(2 ** 84 - 2 ** 31);
printLowWord(2 ** 84);
printLowWord(-Number.MAX_VALUE);
printLowWord(Infinity);
printLowWord(-Infinity);
printLowWord(NaN);
printLowWord({ valueOf() { return -(2 ** 63 + 2048); } });
