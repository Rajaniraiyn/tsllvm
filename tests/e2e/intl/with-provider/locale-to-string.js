for (const tag of [
  "EN-us", "sh-RS", "hy-SU", "de-x-CUSTOM", "no-BOKMAL",
  "en-u-ca-gregory-ca-buddhist", "en-t-en-a0-FOO-a0-bar", "und-Latn",
  "en-US-US", "i-foo", "a\0e", "\uD800", "", {}, null, undefined, 1, 1n,
]) {
  try {
    console.log(new Intl.Locale(tag).toString());
  } catch (error) {
    console.log(error.name, error.message);
  }
}
console.log(new Intl.Locale({
  toString() {
    console.log("coerce tag");
    return "de-de";
  }
}).toString(console.log("method argument")));
try {
  new Intl.Locale("!").toString(console.log("unexpected argument"));
} catch (error) {
  console.log(error.name);
}
