function select(seed) {
  let value = "start";
  let matches = 0;
  for (let i = 0; i < 6; i++) {
    if (value) {
      if (value === "\ud800") matches++;
      if (value != "😀") matches++;
    }
    if (seed === i) value = "";
    else if (i < 3) value = "\ud800";
    else value = "😀";
  }
  return [matches, value, value.length];
}

console.log(select(0), select(2), select(5));
