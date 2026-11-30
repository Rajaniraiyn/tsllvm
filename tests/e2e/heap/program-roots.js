let saved;

function literal() {
  return ["persistent cache", 18014398509481987n];
}

function remember(seed) {
  saved = { label: "binding " + seed };
}

function print() {
  const [text, big] = literal();
  console.log(saved.label, text, big + 1n);
}

remember(42);
print();
remember(13);
print();
