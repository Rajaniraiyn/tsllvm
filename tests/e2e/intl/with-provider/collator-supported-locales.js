console.log(JSON.stringify(Intl.Collator["supportedLocalesOf"](
  ["nds-DE", "de-DE-x-private", "SV-se", "sv-SE", "en-US-u-kn"],
  { localeMatcher: "lookup" },
)));
try {
  Intl.Collator.supportedLocalesOf([], { localeMatcher: Symbol() });
} catch (error) {
  console.log(error.name, error.message);
}
