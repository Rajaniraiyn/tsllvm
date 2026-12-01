const uri = "https://host/a-b_~!?q=é😀&x=#;@+$,()'*";
console.log(encodeURI(uri));
console.log(encodeURIComponent(uri));
console.log(decodeURI("%3b%2F%3f%3a%40%26%3D%2b%24%2c%23%21%25"));
console.log(decodeURIComponent("%3b%2F%3f%3a%40%26%3D%2b%24%2c%23%21%25"));
console.log(JSON.stringify(decodeURIComponent("%00%7f%C2%80%DF%BF%E0%A0%80%EF%BF%BF%F0%90%80%80%F4%8F%BF%BF")));
console.log(JSON.stringify(decodeURI("\ud800%20\udfff")));

for (const value of ["%", "%0g", "%Ｆ0", "%80", "%C0%80", "%E0%9F%BF", "%ED%A0%80",
  "%F0%8F%BF%BF", "%F4%90%80%80", "%F5%80%80%80", "%E2%82", "%E2x82%AC"]) {
  try {
    decodeURIComponent(value);
  } catch (error) {
    console.log(value, error.name, error.message);
  }
}

for (const value of ["\ud800", "\udc00", Symbol()]) {
  try {
    encodeURI(value);
  } catch (error) {
    console.log(error.name, error.message);
  }
}

const originalURIError = URIError;
globalThis.URIError = function Replacement() {};
try {
  decodeURI("%");
} catch (error) {
  console.log(error instanceof originalURIError, error instanceof URIError);
}
globalThis.URIError = originalURIError;

const original = encodeURIComponent;
globalThis.encodeURIComponent = value => "wrapped " + original(value);
const input = { toString() { console.log("coerce"); return "€+"; } };
console.log(encodeURIComponent(input), original(input), decodeURIComponent());
