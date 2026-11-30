// Values with ordinary data properties do not consume a native stack frame
// per level in either direction.
const count = 12000;
const text = "[".repeat(count) + "0" + "]".repeat(count);
const parsed = JSON.parse(text);
console.log(JSON.stringify(parsed) === text);
