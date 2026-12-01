const Locale = Intl.Locale;
class Derived extends Locale {}
const locale = new Derived("sr-Latn-RS-u-ca-gregory-hc-h23-kn-nu-arab", { firstDayOfWeek: "sun" });
const original = Locale.prototype.toString;
const language = Object.getOwnPropertyDescriptor(Locale.prototype, "language").get;
console.log(locale instanceof Derived, Locale === Intl.Locale, Locale.length);
console.log(locale.baseName, locale.language, locale.script, locale.region);
console.log(locale.calendar, locale.hourCycle, locale.numeric, locale.numberingSystem, locale.firstDayOfWeek);
console.log(JSON.stringify(locale.getCalendars()), JSON.stringify(locale.getNumberingSystems()));
console.log(JSON.stringify(locale.getTextInfo()), JSON.stringify(locale.getWeekInfo()));

const maximized = new Derived("zh-TW-u-nu-hanidec").maximize();
console.log(maximized instanceof Derived, maximized instanceof Locale, maximized.toString());
console.log(maximized.minimize().toString());
console.log(Object.prototype.toString.call(locale));

locale.toString = function () { throw "the internal tag should be used"; };
console.log(JSON.stringify(Intl.getCanonicalLocales(locale)));
console.log(JSON.stringify(Intl.getCanonicalLocales([locale, locale])));
console.log(new Locale(locale, { region: "ME" }).baseName);

function error(callback) {
  try { callback(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => Locale("de"));
error(() => language.call({}));
error(() => original.call(new Proxy(locale, {})));
error(() => Locale.prototype.getTimeZones.call({}));

Locale.prototype.toString = function () { return "patched"; };
console.log(new Intl.Locale("en").toString(), original.call(locale));
