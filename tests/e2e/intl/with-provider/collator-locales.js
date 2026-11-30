console.log(new Intl.Collator(["zz-ZZ", "de-DE", "sv-SE"]).compare("ä", "z"));
console.log(Intl.Collator(["zz-ZZ", "sv-SE", "de-DE"]).compare("ä", "z"));
console.log(new Intl.Collator("de-u-co-phonebk").compare("ä", "af"));
console.log(new Intl.Collator("en-US-u-co-emoji").compare("✨", "😀"));
console.log(new Intl.Collator("en-US-u-co-search").compare("✨", "😀"));
console.log(new Intl.Collator("en-US-u-kn").compare("file2", "file10"));
console.log(new Intl.Collator("en-US-u-kn-false").compare("file2", "file10"));
console.log(new Intl.Collator("en-US-u-kf-upper-kn").compare("a", "A"));
console.log(new Intl.Collator("en-US-u-kf-lower").compare("a", "A"));
console.log(new Intl.Collator().compare("ä", "z"));

const list = {
  get length() { console.log("length"); return 1; },
  get 0() { console.log("locale"); return "sv"; },
};
function text() { console.log("compare argument"); return "ä"; }
console.log(new Intl.Collator(list).compare(text(), "z"));
try {
  new Intl.Collator(["sv", "invalid_tag"]).compare(text(), "z");
} catch (error) {
  console.log(error.name, error.message);
}
