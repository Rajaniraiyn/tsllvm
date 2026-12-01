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

function check(value, count) {
  try {
    console.log(value | 0, value & -1, value ^ 3, value << count,
      value >> count, value >>> count);
  } catch (failure) {
    console.log(failure.name);
  }
}

check(-0, 1);
check(-1.9, 35);
check(2147483648, -1);
check(4294967297.75, 2.75);
check(-4294967297.75, 2);
check(2 ** 63 - 1024, 0);
check(2 ** 63, 1);
check(-(2 ** 63), 0);
check(2 ** 63 + 2048, 0);
check(Number.MAX_VALUE, 2);
check(NaN, 0);
check(Infinity, 0);
check(-Infinity, 0);
check({ valueOf() { return 4294967297; } }, 2);
check(3n, 2);
check(Symbol("x"), 0);
