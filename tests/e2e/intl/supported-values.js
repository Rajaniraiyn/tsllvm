const list = Intl.supportedValuesOf;
console.log(list === Intl["supportedValuesOf"], list.name, list.length);
console.log(JSON.stringify(Intl.supportedValuesOf("calendar")));
for (const key of ["collation", "currency", "numberingSystem", "timeZone", "unit"]) {
  console.log(JSON.stringify(list(key)));
}
const first = list("unit");
first[0] = "changed";
console.log(list({ toString() { console.log("coerce key"); return "unit"; } })[0]);
for (const key of ["Calendar", "unit\0", undefined, Symbol("unit")]) {
  try { list(key); } catch (error) { console.log(error.name, JSON.stringify(error.message)); }
}
