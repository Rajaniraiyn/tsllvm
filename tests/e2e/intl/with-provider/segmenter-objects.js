const Segmenter = Intl.Segmenter;
const originalSegment = Segmenter.prototype.segment;
class WordSegmenter extends Segmenter {}

const segmenter = new WordSegmenter("en-US-u-nu-arab", { granularity: "word" });
const settings = segmenter.resolvedOptions();
settings.locale = "modified";
console.log(segmenter instanceof WordSegmenter, Segmenter === Intl.Segmenter);
console.log(JSON.stringify(segmenter.resolvedOptions()));

const segments = segmenter.segment("go! 👩🏽‍🚀");
const containing = segments.containing;
const first = segments[Symbol.iterator]();
const second = segments[Symbol.iterator]();
const next = first.next;
console.log(Object.getPrototypeOf(Object.getPrototypeOf(first)) === Iterator.prototype);
console.log(first[Symbol.iterator]() === first, Object.prototype.toString.call(first));
console.log(JSON.stringify(next.call(first)), JSON.stringify(next.call(first)));
console.log(JSON.stringify(next.call(second)), JSON.stringify(containing.call(segments, 5)));
console.log(JSON.stringify([...first]));
console.log(JSON.stringify(next.call(first)), JSON.stringify(next.call(first)));
console.log(JSON.stringify(Array.from(segments, (part) => part.segment)));
console.log(JSON.stringify(new Segmenter().segment("").containing(0)));

function error(run) {
  try { run(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => Segmenter());
error(() => originalSegment.call(new Proxy(segmenter, {}), "text"));
error(() => containing.call({}, { valueOf() { throw "must not coerce index"; } }));
error(() => next.call({}));

Segmenter.prototype.segment = function () { return "patched"; };
console.log(new Intl.Segmenter().segment("unused"));
console.log(originalSegment.call(segmenter, "real").containing(0).segment);
Segmenter.supportedLocalesOf = function () { return ["patched"]; };
console.log(JSON.stringify(Intl.Segmenter.supportedLocalesOf(["fr"])));
