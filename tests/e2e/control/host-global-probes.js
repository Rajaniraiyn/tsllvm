console.log(typeof TextEncoder, typeof TextDecoder, typeof navigator, typeof performance);
console.log(typeof atob, typeof btoa, typeof fetch, typeof WebAssembly);
console.log(false ? new TextDecoder() : "right", true ? "left" : new TextEncoder());
console.log(false && new TextEncoder(), true || new TextDecoder(), false ?? fetch);
if (false) {
  var dead = new TextDecoder();
} else {
  console.log(typeof dead);
}
{
  const TextEncoder = 42;
  console.log(typeof TextEncoder);
}
