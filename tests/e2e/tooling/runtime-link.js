function second(first, second) {
  return first ? second : first;
}

const args = ["first", "second"];
console.log(second(...args), second(...args.slice(0, 1)));
