function show(value) { console.log(JSON.stringify(value)); }

const options = {
  get localeMatcher() { console.log("matcher"); return "lookup"; },
  get granularity() { console.log("granularity"); return "word"; },
};
const locales = {
  get length() { console.log("locale length"); return 2; },
  get 0() { console.log("locale zero"); return "zz-ZZ"; },
  get 1() { console.log("locale one"); return "th-TH-u-nu-latn"; },
};
const input = { toString() { console.log("input"); return "ภาษาไทยเขียนติดกัน"; } };
const index = { valueOf() { console.log("index"); return 5.9; } };
show(new Intl.Segmenter(locales, options).segment(input).containing(index));

let requested = "ja-JP";
show(new Intl.Segmenter(requested, { granularity: "word" })
  .segment("東京タワーに行く").containing(3));
requested = "fr";
show(new Intl.Segmenter(requested, { granularity: "sentence" })
  .segment("Bonjour ! Au revoir.").containing(10));
show(new Intl.Segmenter().segment("a👩🏽‍🚀b").containing(2));
show(new Intl.Segmenter(requested).segment("abc").containing(Infinity));
show(Intl.Segmenter.supportedLocalesOf(["sr-Latn-RS", "zz-ZZ", "th-u-nu-thai", "th-u-nu-thai"]));

try {
  new Intl.Segmenter(["en_XX"], options).segment(input).containing(index);
} catch (error) {
  console.log(error.name, error.message);
}
