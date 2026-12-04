// A loop that allocates only through a method call and string building,
// like a parser library driven from module code.
const library = {
  render(text) {
    const words = text.split(" ");
    let out = "";
    for (let index = 0; index < words.length; index++) {
      out += "<b>" + words[index] + "</b>";
    }
    return out;
  },
};

const scale = process.argv[2] === "10x" ? 10 : process.argv[2] === "1x" ? 1 : 0.01;
let total = 0;
for (let index = 0; index < 40_000 * scale; index++) {
  total += library.render(`document ${index} with words ${index % 7}`).length;
}
console.log(total);
