// difftest: tz UTC America/Los_Angeles Asia/Kolkata Australia/Lord_Howe
const epoch = new Date(0);
const negative = new Date(-1);
const invalid = new Date(undefined);
console.log(typeof Date, Date.name, Date.length, epoch instanceof Date);
console.log(Object.prototype.toString.call(epoch), Object.prototype.toString.call(Date.prototype));
console.log(epoch, negative, invalid, {date: epoch});
epoch.note = "epoch";
console.log(epoch, [negative, invalid]);
console.log(Date.UTC(99), Date.UTC(2000, -1, 32, -1, 0, 0, -1), Date.UTC(-0.9));
console.log(new Date(8640000000000000), new Date(-8640000000000000), new Date(8640000000000001));
console.log(new Date(-0.8).getTime(), new Date(-1.8).getTime(), new Date(null).valueOf());
console.log(negative.toISOString(), negative.toUTCString(), negative.toGMTString());
console.log(negative.getUTCFullYear(), negative.getUTCMonth(), negative.getUTCDate(), negative.getUTCDay());
console.log(negative.getUTCHours(), negative.getUTCMinutes(), negative.getUTCSeconds(), negative.getUTCMilliseconds());
console.log(JSON.stringify([epoch, invalid]), invalid.toJSON());
try { invalid.toISOString(); } catch (error) { console.log(error.name, error.message); }
try { Date.prototype.getTime.call({}); } catch (error) { console.log(error.name, error.message); }

const utc = new Date(NaN);
console.log(utc.setUTCMonth(5), utc.setUTCFullYear(2000, 1, 29), utc.toISOString());
console.log(utc.setUTCHours(25, 61, -1, 1001), utc.toISOString());
console.log(utc.setUTCMinutes(-1), utc.setUTCSeconds(60, 500), utc.setUTCMilliseconds(-1), utc.toISOString());
console.log(utc.setUTCMonth(15, 0), utc.setUTCDate(-1), utc.setTime(-0.4), utc.toISOString());

console.log(new Date(epoch).getTime(), new Date({valueOf() { return 42; }}).getTime());
const method = Date.prototype[Symbol.toPrimitive];
console.log(method.call({toString() { return "str"; }, valueOf() { return 17; }}, "default"));
console.log(method.call({toString() { return "str"; }, valueOf() { return 17; }}, "number"));
console.log(Date.prototype.toJSON.call({valueOf() { return 42; }, toISOString() { return "custom"; }}));

const copied = new Date(0);
console.log(copied.setUTCMinutes({valueOf() { copied.setTime(86400000); return 5; }}), copied.toISOString());
console.log(Object.getOwnPropertyDescriptor(Date.prototype, Symbol.toPrimitive).writable);
console.log(Date.prototype.toGMTString === Date.prototype.toUTCString, Date.prototype.valueOf === Date.prototype.getTime);

const saved = Date.UTC;
function replaceDuringArgument() {
  Date.UTC = function (x) { return x + 1; };
  return 1970;
}
console.log(Date.UTC(replaceDuringArgument()), Date.UTC(2), saved(1970));
const alias = Date;
globalThis.Date = { UTC(x) { return x + 2; }, parse(x) { return x + "!"; } };
console.log(Date.UTC(2), Date.parse("patched"), new alias(0).toISOString());
globalThis.Date = alias;
console.log(Date.UTC(3));
console.log(typeof Date(), Number.isInteger(Date.now()), Number.isInteger(new Date().getTime()));
