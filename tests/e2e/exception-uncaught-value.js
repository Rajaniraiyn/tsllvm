function leaf() {
  throw 1;
}

try {
  leaf();
} finally {
  console.log("before exit");
}
