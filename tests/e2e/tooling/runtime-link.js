function second(first, second) {
  return second;
}

const args = ["first", "second"];
console.log(second(...args), second(...args.slice(0, 1)));
