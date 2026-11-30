// difftest: compare-stderr
function leaf() {
	throw 23n;
}

try {
  leaf();
} finally {
  try {
    throw 42;
  } catch (error) {
    console.log("finally caught", error);
  }
}
