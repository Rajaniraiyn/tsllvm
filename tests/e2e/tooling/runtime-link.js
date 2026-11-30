function second(first, second) {
  return first ? second : first;
}

const args = ["first", "second"];

function printValues(flag) {
  const marker = flag ? "present" : "";
  if (marker) {
    console.log(second(...args), second(...args.slice(0, 1)));
  }
}

printValues(true);
