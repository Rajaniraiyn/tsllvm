const locales = Intl.getCanonicalLocales(['SV-se', 'FR-fr']);
console.log(new Intl.Collator(locales[0]).compare('ä', 'z'));
console.log(new Intl.DisplayNames(locales[1], { type: 'region' }).of('US'));
