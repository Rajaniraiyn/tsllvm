let text = "";
for (let i = 0; i < 12000; i++) {
  text += (i & 1) === 0 ? "é" : "b";
}
console.log(text.length, text.charCodeAt(0), text.charCodeAt(text.length - 1));
