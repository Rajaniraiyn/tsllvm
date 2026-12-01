function show(value) { console.log(JSON.stringify(value)); }
function argument() { console.log("argument"); }

let tag = "th-TH";
show(new Intl.Locale(tag).getCalendars(argument()));
show(new Intl.Locale(tag).getHourCycles());
show(new Intl.Locale(tag).getNumberingSystems());
show(new Intl.Locale(tag).getTimeZones());
tag = "fa";
show(new Intl.Locale(tag).getCalendars());
show(new Intl.Locale(tag).getNumberingSystems());
show(new Intl.Locale(tag).getTimeZones());
show(new Intl.Locale("de-u-co-phonebk").getCollations());
show(new Intl.Locale("zh-Hant").getCollations());
show(new Intl.Locale("en-u-ca-foo-hc-h23-co-emoji-nu-abc").getCalendars());
show(new Intl.Locale("en-u-ca-foo-hc-h23-co-emoji-nu-abc").getNumberingSystems());
show(new Intl.Locale("en", { hourCycle: "h24" }).getHourCycles());
show(new Intl.Locale("en-001").getTimeZones());
