const jsesc = require("./jsesc.js");

const text = "Café 😃\n\u2028\uD800";
console.log(jsesc(text, { wrap: true, es6: true }));
console.log(jsesc("</script><!--", { isScriptContext: true, wrap: true }));
console.log(jsesc({ text, values: [1, 31, true, null] }, { json: true, compact: false }));
console.log(jsesc([16, 31], { numbers: "hexadecimal", lowercaseHex: true }));
