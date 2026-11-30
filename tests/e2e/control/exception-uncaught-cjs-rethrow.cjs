// difftest: compare-stderr
try {
  throw 42;
} catch (number) {
  const name = "é😀"; throw name + number;
}
