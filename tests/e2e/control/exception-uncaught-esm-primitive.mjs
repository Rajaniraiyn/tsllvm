// difftest: compare-stderr
function leaf() {
  throw "message\n\uD800\0end";
}

try {
  leaf();
} finally {
  console.log("before exit");
}
