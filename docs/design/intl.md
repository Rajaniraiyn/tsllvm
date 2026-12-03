# Native internationalization

Use ICU4C behind C runtime adapters and pin its code and data to the Node
oracle. The current mise pin, Node 26.13.1, reports ICU 78.3, CLDR 48.0,
Unicode 17.0 and tzdata 2026e. Version the provider artifacts with those
inputs and verify the versions when building them. On an oracle upgrade,
run the Intl differential fixtures before advancing the provider pin.
[Node Intl build modes](https://github.com/nodejs/node/blob/v26.13.1/BUILDING.md#intl-ecma-402-support) ·
[ECMA-402](https://tc39.es/ecma402/)

## Data and startup

The Linux x86-64 Node binary installed by mise exports a 33,107,952-byte
`icudt78_dat`. Extracting the symbol's bytes from its ELF section and listing
the bundle with ICU's `icupkg -l` yielded 4,305 resources. The table sums
the uncompressed sizes from `icupkg -x '*'`, in KiB rounded to the nearest
integer. It keeps shared root, pool and index bundles in each selected tree
and matches locale filenames by language prefix. The figures overlap.
They model resource families before key-level filtering and dependency
closure and exclude code, package headers and object alignment. The English
column includes all English variants, so it also gives an initial budget for
the smaller en-US profile.

| Service | Resources counted | English | English, German, French, Japanese | All locales |
| --- | --- | ---: | ---: | ---: |
| NumberFormat | Main locale, currency, unit, and rule-based number trees, numbering and plural data | 1,131 | 1,407 | 10,543 |
| DateTimeFormat | Main locale and zone trees, calendars, periods, and time-zone data | 1,004 | 1,145 | 7,074 |
| Collator | Collation tree and compatibility normalization | 990 | 1,163 | 3,343 |
| PluralRules | Shared plural rules and ranges | 39 | 39 | 39 |
| RelativeTimeFormat | Main locale tree, numbering and supplemental data | 593 | 675 | 3,750 |
| ListFormat | Main locale tree | 350 | 432 | 3,750 |
| Segmenter | Break rules and all dictionaries | 3,717 | 3,723 | 3,730 |
| Locale | Aliases, likely subtags, extension keys and supplemental data | 281 | 281 | 281 |
| DisplayNames | Main locale, language, region, currency and zone trees | 1,288 | 1,586 | 14,377 |
| String normalization | External compatibility normalization data | 55 | 55 | 55 |

Some ICU data lives in the code libraries. Canonical normalization is one
example. Keep the break dictionaries available when segmenting arbitrary
input, even if the selected formatting locale is English. For exact
en-US and other profiles, generate packages from ICU source with locale,
feature and resource-key filters and preserve fallback dependencies. Measure
the linked result before treating any row above as a release size.

The packages emitted by `mise run intl:service-data` retain the pinned
oracle's common alias and likely-subtag resources and ICU's transitive
resource dependencies. Their on-disk data sizes are measured in bytes.

| Profile | en-US | en-US, de-DE, fr-FR, ja-JP | All locales |
| --- | ---: | ---: | ---: |
| NumberFormat | 1,226,096 | 1,452,192 | 10,604,048 |
| DateTimeFormat | 1,378,464 | 1,581,072 | 10,960,560 |
| Collator | 1,358,368 | 1,525,856 | 3,789,120 |

A data object combining all three services for en-US, de-DE, en-IN,
ar-EG, en-GB and sv-SE contains 3,040,224 bytes of common data. Its
static C probe matched Node for the measured formats, comparison,
canonicalization and time-zone data. Output sizes exclude the code
archives. A restricted package still needs an explicit available-locale
set in the compiled service. Dependency resources can include other locales.
DateTimeFormat also loads currency and rule-based
numeric resources through ICU's number formatting internals. The provider
probe checks a DateTimeFormat-only package to catch this dependency.

A stripped Linux x86-64 C experiment linked the NumberFormat data from
an earlier profile without the likely-subtag resource. The three complete
probe executables occupied 2,497,416, 2,722,696 and 11,873,160 bytes with
section GC. From process entry through opening an en-US formatter and
formatting the first value, the medians across 25 fresh processes with
a warm filesystem cache were 281, 294 and 357 microseconds. The timings
exclude process loader time, canonicalization and tsllvm's runtime.

Using the measured packages above and the same first-use method for the
other services, DateTimeFormat took 5.63, 5.18 and 5.40 ms. The stripped
probe executables occupied 4,226,440, 4,427,144 and 13,806,984 bytes.
Collator took 188, 202 and 209 microseconds, with executables of
2,116,208, 2,280,048 and 4,545,136 bytes.

As a shared-library baseline, Arch Linux's ICU 78.3 libraries measure
2,144,304 bytes for common code, 3,721,776 for internationalization code
and about 32 MiB for data. A small C probe timed `dlopen(RTLD_NOW)`
and the first ICU service initialization separately, after process entry.
Medians across 25 fresh processes per service with a warm filesystem cache
were 1.83 ms + 0.34 ms for en-US decimal, 1.99 ms + 4.86 ms for en-US
short date and time, 1.80 ms + 0.26 ms for en-US collation and
1.24 ms + 0.06 ms for NFKC. The probe used the system provider, whose
tzdata can differ from Node's. Repeat first-use measurements with cold
filesystem caches and compiled fixtures before making a provider profile
the default for those fixtures.

## Provider and link contract

A default build that can observe an Intl service selects that service's
full locale data for Node compatibility. An explicit
`-C intl-locales=en-US,de-DE` selects a smaller available-locale profile.
`-C intl-locales=all` selects full data. Resolve requests against the
selected service's available locales using ECMA-402 negotiation. Preserve
required parents and internal resources independently of advertised public
locales. An explicit profile can change the supported set and fallback
relative to full Node. It is a deployment choice. Host-dependent default
locale and default time zone are runtime inputs. Share the host time-zone
policy with Date and test Node's handling of `TZ` changes.

The ordinary Date runtime can keep libc's loaded zone while `TZ` is
unset. Initialize at first use, refresh when an explicit `TZ` is
present, and refresh on the transition back to the system zone. This
preserves offset lookup for each instant, including DST transitions,
without asking libc to load the default zone on every conversion.
[Node timezone update hook](https://github.com/nodejs/node/blob/v26.13.1/src/node_env_var.cc#L72)

Use static ICU4C code archives with function and data sections and an ICU
common-data object assembled for the union of reachable services. Cache the
archive and data products by provider version, target, profile and service
set. The Linux x86-64 release ships target provider artifacts beside the
compiler. Combined service data covers unions without a dedicated object,
using the same locale profile as the original request.
Ordinary builds with no reachable Intl must link with neither the provider
archives nor a data object and run no ICU initialization. Cross compilation
uses artifacts for the selected target. Report a missing required provider
at compile or link time, with the service and target in the diagnostic.

Use the intrinsic registry and the program's link view to propagate
service demand. Include prototype property lookup, aliases, escape,
compiled eval and computed keys. A static key can restrict the set only
when the receiver and possible reentry support that conclusion. Unknown
lookups that can observe Intl retain the possible services. Apply the same
demand to the whole-runtime bitcode and precompiled-runtime paths, removing
materializers and handlers for excluded services before those handlers
can root provider symbols. Fold a formatter only after proving the
intrinsic identity, effect-free inputs, the provider profile, and the
absence or irrelevance of host defaults.
[Shared core](unified-core.md) · [Value facts](value-facts.md)

On main, direct provider operations carry their service references through
LLVM lowering. Fixed provider arguments use the shared native runtime-call
lowering, which derives each provider declaration from its C signature and
passes the address to the runtime entry. The backend reads the surviving references after
internalization and dead-code elimination. Ordinary locale method values
need startup registration for their providers. Computed reads of an
identified primitive prototype retain the services that prototype can
expose. Escaping a prototype retains its services for indirect reads and
reflection, even when a later invocation can fail before using ICU.
A literal part of a concatenation bounds the property names it can reach,
including when the receiver comes from an opaque argument. A possible
prototype lookup retains services from escaped primitive constructors.
An unconstrained key on a receiver whose prototype is not known to expose
locale methods still needs interprocedural link facts. The literal-key rule covers other lookup paths
and excludes names on fresh records confined to native console formatting.
Date locale methods contribute receiver and key facts to the initial link
demand walk alongside realm bindings and normalization. After slot promotion
and canonicalization, a single provider pass collects primitive locale and
RegExp demand from the simplified IR.
[#342](https://github.com/Rajaniraiyn/tsllvm/pull/342),
[#450](https://github.com/Rajaniraiyn/tsllvm/pull/450),
[#461](https://github.com/Rajaniraiyn/tsllvm/pull/461),
[#476](https://github.com/Rajaniraiyn/tsllvm/issues/476)

NumberFormat, DateTimeFormat and RelativeTimeFormat share native result
handling for provider-owned UTF-16. The helper validates string length,
copies into JS storage and releases the provider allocation. The
service still controls its observable error conversion.
[#321](https://github.com/Rajaniraiyn/tsllvm/pull/321)

On the provider side, list and relative-time formatting and date interval
formatting share the copy from an ICU `UFormattedValue` into owned UTF-16.
The service keeps its own ICU result lifetime and result processing.

Shared-library ICU can serve as a development probe. A consumer's installed
ICU can have different names, collation and time-zone rules even when its
API is compatible. ICU4X offers finer-grained baked data, but adopting it
would require a separate audit of every output and locale-selection rule
against the ICU4C-backed oracle. Start with the provider Node uses and
test the ECMA-402 adaptation separately. ICU's raw defaults are not a
substitute for that adaptation.
ICU 78.3's public C language-tag builder and legacy
`uloc_canonicalize` leave `sh-RS` and `hy-SU` unchanged. Node's
canonicalizer returns `sr-Latn-RS` and `hy-AM`, respectively. Use
structural validation separately and apply the pinned CLDR alias
rules before enabling JavaScript entry points. Locale matching also
needs the service's advertised locale set. The pinned Node profile
uses prefix lookup for both accepted `localeMatcher` values. Its ICU
best-fit matcher is behind the disabled experimental flag
`harmony_intl_best_fit_matcher`. Keep this gate with the oracle
version and review it on upgrades.
[Node locale resolution](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/intl-objects.cc) ·
[Node V8 flag defaults](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/flags/flag-definitions.h)

The pinned Linux x86-64 provider calls ICU's locale canonicalization
member through a provider-private C declaration of the Itanium symbol.
The public `ULocale` wrapper in the pinned source owns the same ICU
object type. The provider verifies this binding by comparing canonical
tags with Node. The C ABI exposed to tsllvm carries UTF-16 input, an
owned canonical tag and an error status. A public ICU C entry point can
replace the private binding on an ICU upgrade and is needed for other
provider ABI targets.
[ICU4X provider model](https://icu4x.unicode.org/2_2/tutorials/data-management/) ·
[Node ICU maintenance](https://github.com/nodejs/node/blob/v26.13.1/doc/contributing/maintaining/maintaining-icu.md)

## Unicode string normalization

`String.prototype.normalize` is locale independent. Use generated Unicode
17.0 decomposition, combining class and composition tables in a small C
kernel. This gives the four ECMA-262 normalization forms without linking
ICU code or locale data for this method alone. The method is installed by
the shared registry when the link view can observe it. Whole-runtime
bitcode drops the unreachable kernel. The precompiled runtime resolves a
weak native reference only when the driver includes the kernel object. A
computed lookup or reflection that could expose the method keeps it.
In a precompiled-runtime C probe, adding the normalization object increased
the linked executable from 548,856 bytes to 651,600 bytes. The omitted
build had neither the tables nor the original method.
[Unicode normalization](https://www.unicode.org/reports/tr15/tr15-57.html) ·
[ECMA-262 String.prototype.normalize](https://tc39.es/ecma262/#sec-string.prototype.normalize)

## Direct locale list calls

The first JavaScript entry point is a direct call to
`Intl.getCanonicalLocales` in a linked program with no observable access
to the realm and no dynamic-source route to the binding. The front end
uses the existing realm observation analysis to elide the namespace
lookup. A program that can observe the lookup requires the materialized
realm path and is rejected at compile time while that path is pending.
The call lowers through `dyn.intl.canonicalize_locales`. The link view
carries its provider demand to the driver only when the operation is
present. The runtime observes HasProperty, Get and ToString in order and
uses the common exception completion path. The provider converts one tag
at a time and the runtime deduplicates canonical results.

A read may also materialize the original `getCanonicalLocales` function
when the graph proves the namespace lookup. It has ordinary function
properties, one stable native callable per realm, and the same provider as
the direct call. Static computed property reads share the same identity.
The function lives in the traced realm state. Locale lists keep the owned
canonical ASCII tags across calls into JavaScript, and result arrays create
JavaScript strings when they publish those tags.

An immediate `new Intl.Locale(tag).toString()` shares that provider and
keeps the Locale constructor's distinct errors. The tag is converted and
validated before any arguments to `toString` run. The result is the
canonical tag and no JavaScript Locale object needs to be allocated.
When options are supplied, coerce the tag and options before validating
the initial tag. Apply language, script, and region changes before reading
the Unicode keyword options in Node order. ICU validates the former at
each read and reports deferred keyword syntax failures after later reads.
The builder is owned by the compiled call and released on abrupt
completion. Its final canonical tag still serves as scalar formatter state.
[Node Locale option order](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-locale.cc)
An immediate `maximize` or `minimize` followed by `toString` also stays
scalar. Transform the base locale with ICU's likely-subtag data and
reattach the source extensions. Validate the constructor input before
transformation arguments, then evaluate serialization arguments after
the transformation. [Node Locale transformations](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-locale.cc#L481)
Immediate reads of the Locale base name, subtags, and Unicode-keyword
properties share the constructor validation and use ICU's parsed locale.
Immediate text and week information return ordinary result objects after
argument evaluation. Direction comes from ICU's script inference. Week
information uses ICU's calendar rules for territory, subdivision, the
calendar extension and a first-day override. The 675,952-byte week-only
profile adds root calendar resources to the locale-only profile. For calls with
NumberFormat, DateTimeFormat or DisplayNames the selected data already
contains those resources.
The locale-only bundle is 382,240 bytes. Its shared timezone-type table
adds 21,296 bytes, including alignment. ICU loads it while initializing
all Unicode-keyword aliases, including calendars and numeric collation.
The original service sizes above precede this requirement. Their profiles
without DateTimeFormat also retain the table.
Observable Locale objects store the canonical tag in a private slot.
Locale negotiation and other Locale constructors read that slot even
when the object's string conversion is replaced. Transformed values use
the realm's original Locale prototype. The five list-valued information
methods query ICU preferences, calendar lists, collations, numbering
systems and regional time zones. A present keyword returns a fresh
singleton array. The full date and collation data union supplies these
queries at 14,388,736 bytes of ICU data. Tag validation and unobservable
scalar transformations retain the alias-only profile.
[Node Locale constructor](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/builtins/builtins-intl.cc)

`Intl.supportedValuesOf` uses a generated catalog from the pinned
Node distribution. Its six ordered lists occupy 8,523 bytes of packed
ASCII with terminators. The native runtime converts the key once and
creates a fresh array for each call. The catalog links independently of
ICU and locale profiles. A direct call can elide the native function
object, which materializes on observation.
[ECMA-402 supportedValuesOf](https://tc39.es/ecma402/#sec-intl.supportedvaluesof)

## Direct default NumberFormat expressions

The same realm proof admits an immediate default-format call on a fresh,
unobservable `Intl.NumberFormat("en-US")`. It elides the formatter object,
retains argument evaluation and number-hint primitive conversion, and
sends doubles or exact decimals to ICU as appropriate. The resulting
`dyn.intl.number_en_us` operation selects the en-US number profile by
default because this expression cannot observe other available locales.
`-C intl-locales=all` or an explicitly prepared locale set overrides the
profile. The number data includes canonicalization resources, so a
program calling both direct entries links one common-data object.

In the same proof domain, a NumberFormat options literal can be
specialized when no code can obtain or mutate its prototype, and all its
recognized properties are literal data. The native percent and currency
paths compute the ICU skeleton from the selected style, currency,
display and accounting options. NumberFormat and PluralRules share the
front end's digit and rounding rules. NumberFormat also sets grouping,
sign display, and scientific, engineering or compact notation through
the same skeleton. Compact formatting applies Node's combined integer
and significant-digit defaults and its minimum-two grouping. Nonstandard
currency notation uses decimal precision defaults.
Sanctioned simple and compound units use ICU unit identifiers. The percent
numerator follows the pinned Node presentation for short and narrow units.
Compound units need `grammaticalFeatures.res`, which adds 5,040 bytes to
the full number profile. The full profile contains 10,630,384 bytes and the
`en-US,de-DE` profile contains 1,336,976 bytes of ICU data.
The C runtime shares mathematical-value coercion with the default decimal path.
Immediate and private `formatToParts` calls pass the same mathematical
value and formatter settings to ICU. A native span sweep partitions
overlapping fields into ordered parts, including grouping inside integer
fields and literal gaps. The runtime allocates only the returned array
and its part objects.
NumberFormat and PluralRules share support for literal rounding priorities
and increments. Combined precision uses ICU's relaxed or strict selection
between significant and fraction digits. Increments retain the resolved
fraction scale. The native runtime reads NumberFormat options after locale
list canonicalization, preserving separate getter and numerical coercion
steps for digit options. Currency defaults come from the pinned provider,
including when an increment is applied. Dynamic immediate and primitive
locale-method calls carry the effective locale and precision as separate
values through lowering. They use the same formatter and parts writer as
the constant-skeleton path and retain the same number data profile.
Ordinary Number and BigInt locale methods enter the same provider through
the intrinsic registry. They check the receiver's internal numeric value
before reading locales or options and preserve exact decimal BigInts.
Saved methods keep their native entry after a prototype property changes.
The link view registers the shared provider for observable calls, while
proven immediate calls keep their scalar operations.
Array and TypedArray locale methods share the native join builder and
cycle check. They capture length once and invoke each present element's
current locale method with both arguments. Typed arrays validate the
receiver and use integer-indexed reads, including after a callback
detaches the backing buffer. Object's fallback invokes the receiver's
current toString method and returns its value without conversion.
[Node array locale joins](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/builtins/array-join.tq)
Number ranges use ICU's automatic collapse and approximation fallback.
They retain the public locale separately because the range formatter
rebuilds the scalar skeleton against that locale. Mixed exact decimal and
double endpoints use ICU's own decimal conversion with explicit signed
zero and infinity. Range parts use the same field partitioning as single
numbers, plus ICU's source spans. The archive retains the range adapter
only when reachable code uses it.

The optionless direct NumberFormat path also accepts dynamic locale lists.
The number data object advertises its exact locale set separately from
ICU fallback resources. The full set is generated against the pinned Node
oracle. The constructor canonicalizes the entire request list and selects a
locale with the shared prefix lookup before it evaluates any format
arguments. The full profile follows Node's ICU host fallback and validates
only the NumberFormat numbering-system extension. Restricted profiles
match against the advertised set and choose a supported default.
The full advertised set adds a 5,656-byte ELF section.

The same literal options can be paired with a runtime locale list.
Resolve the locale before any format operands, then apply the static
skeleton at that locale. A negotiated numbering-system extension also
selects the skeleton's ICU numbering system. Primitive Number and BigInt
locale methods reuse the path when the prototype lookup can be elided.

An optionless NumberFormat, or a NumberFormat with proven literal
options, may live in a private `const` binding if every reference is the
receiver of an immediate `format` call and the binding is unexported.
Resolve a dynamic locale once at the declaration and keep it in the existing
slot or captured cell. Literal options use a static ICU skeleton. Each
invocation reads the binding before its arguments, preserving the TDZ.
An observed formatter uses a realm-local constructor and prototype.
Branded private slots retain its configuration and the getter caches the
bound format function. The inherited legacy constructor wrapper uses the
shared isolate fallback symbol. Only the format getter and resolvedOptions
unwrap it. Range and part methods check the actual receiver. Each call to
resolvedOptions creates a fresh ordinary object in specification order.
[Node NumberFormat](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-number-format.cc) ·
[Node locale matching](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/intl-objects.cc)

The Number and Collator adapters also serve locale methods on primitive
literals. Optionless `localeCompare` uses the Collator locale resolver,
after it converts the comparison argument to a string. An explicit en-US
call can also share the literal Collator options. This path requires
a linked source graph in which
the respective prototype cannot be obtained or replaced. The proof treats
reflection, computed keys that could name a prototype path, constructor
and prototype references, and external native links as observable. Code
that reaches those paths requires the ordinary materialized intrinsic.
With this proof, a named `localeCompare` call on a dynamic receiver
checks for a primitive or boxed String. It captures any ordinary method
value before evaluating the arguments and calls that value through the
shared native invoke path. The String path uses the native Collator.
The same proof permits immediate locale calls on a fresh ordinary Date.
Read its internal time directly, preserve invalid-Date behavior, and use
distinct date, time, and combined ICU skeletons in the host zone. The
optionless path accepts the date-service locale list, including an
explicit hour-cycle extension. Snapshot the internal time before
canonicalizing locales and return the invalid date string before reading
the locale list.

## Direct default DateTimeFormat and Collator expressions

Each constructor's ordinary `supportedLocalesOf` method queries the
same advertised locale profile as its constructor. Ordinary lookup
observes writes through any alias of the constructor.
Canonicalize and deduplicate the request list before reading the
`localeMatcher` option. Keep each accepted canonical request intact,
including extensions, and omit the default fallback. The pinned Node
build uses the same prefix lookup for both accepted matcher names.

An optionless DateTimeFormat selects from the advertised date-service
locale profile. Use the shared lookup and numbering-system validation and
check the calendar extension against ICU's calendar enumeration. Use the
selected locale for pattern generation and formatting, including calendar
rules and numbering. The resolver initializes the default zone after
locale-list effects and before any format arguments are evaluated. A
restricted profile exposes only the requested locale set. The full date
bundle is 10,960,560 bytes with a 5,698-byte locale section. The
`en-GB,ar-EG` profile is 1,462,400 bytes with 14 bytes of locale metadata.
The two profiles reproduced the date probes under UTC and New York.

The fresh-service lookup proof also covers immediate default en-US
DateTimeFormat and Collator calls. DateTimeFormat initializes the cached ICU
host zone at the constructor's position, before the format arguments run.
The formatter uses the ICU default TimeZone directly so ICU retains the raw
offset for custom POSIX zones. JavaScript currently has no compiled
`process.env` access. Supporting Node's `TZ` mutation also requires exposing
its zone redetection and retaining the captured zone on each formatter.
Date formatting reuses TimeClip and the realtime clock from the Date runtime.
Immediate en-US DateTimeFormat also lowers literal date and time components
to ICU skeletons after proving the options prototype unobservable. An explicit
UTC selection establishes the zone without querying the host default. Literal
date and time styles use ICU's style formatters with the same zone, calendar,
and TimeClip handling.
An explicit literal zone resolves before evaluation of the format arguments.
The formatter accepts case-insensitive ICU/IANA IDs and ECMAScript offset
forms. Offsets keep the distinction between UTC and a zero-offset GMT zone
when the pattern prints the zone name. The native resolver uses the complete
zone identifiers in the DateTimeFormat data profile. A differential probe
against the pinned Node release matched all 638 ICU zone IDs at two
instants, including rejection of the ICU `Factory` pseudo-zone.
Fresh Date locale methods reuse the same en-US skeleton and style adapters
for literal options. They supply defaults from their required date, time
or combined field groups. The receiver's internal time is checked after
argument expressions run and before an explicit zone is validated. An
invalid receiver time returns `Invalid Date` without consulting the zone.
Immediate DateTimeFormat calls and fresh Date locale methods also accept
runtime options. Locale matching, calendar, numbering system and hour
cycle resolve before the time-zone lookup. Component getters precede
style validation and format-argument evaluation. The native pattern
generator selects the effective hour cycle and rebuilds style patterns
whose hour fields differ. These calls share the Date provider and keep
the resolved locale, pattern, zone and flags in native values.
DateTimeFormat parts use the same native formatter and ICU field iterator.
The runtime keeps literal gaps, applies Node's space handling and writes
UTF-16 fields including fractional seconds, related years and year names.
Only calls that produce parts retain the Date parts adapter.
Date ranges derive their interval skeleton from the scalar formatter's
resolved pattern. Both endpoints use proleptic clones of the same
calendar, zone and hour cycle. ICU interval spans label start, end and
shared parts. If ICU finds no range at the selected precision, the
scalar formatter supplies the text and shared parts.
Observable DateTimeFormat constructors, prototypes and instances use the
realm's private formatter slots. The format getter caches its bound
function. NumberFormat and DateTimeFormat share legacy wrapper storage.
DateTimeFormat retains the public locale separately from the effective
ICU locale. Resolved options read the concrete ICU calendar, zone and
pattern and return a fresh options object.
Ordinary Date locale prototype methods use the same registered provider as
the immediate methods. The link view retains the Date locale adapter when
Date and locale method lookup are both reachable. The analysis follows
property-key conversion back to a known string or numeric operand. Saved
methods retain their native entry and ordinary lookup observes replacement. The runtime
snapshots the Date's internal time before locale or option getters run.
Standalone Date formatting and arithmetic can link without ICU. An
unrelated computed lookup on the original realm global or on a known
array does not retain Date locale data. Unknown receivers and observable
prototype mutation retain the provider.
Collator converts its two arguments to strings in order and compares
length-delimited UTF-16. When the options prototype is also unobservable,
immediate en-US sort Collators accept literal sensitivity, case-first,
numeric, and ignore-punctuation settings. The compiler passes ICU option
fields through the same native comparison path. Literal search usage selects
ICU's search tailoring. For sort usage, a well-formed collation name takes
effect only when it is available for en-US. Unsupported names choose the
default collation as in Node.
Optionless Collator calls also share the NumberFormat locale-list path.
Collator advertises the locales for its own service and negotiates `co`,
`kn`, and `kf`. The driver uses the full Collator profile for dynamic lists
unless an explicit prepared locale profile is selected. The pinned full
profile contains 3,810,416 bytes of ICU data and 670 bytes of advertised
locale metadata.
Runtime Collator options are read in Node order after the locale list is
canonicalized. Supported explicit options override the selected locale
keywords. Search chooses the locale's ICU search tailoring. The provider
represents the comparison configuration as an ICU locale ID with its
effective settings. Collator's `compare` coerces both strings after
construction. The `localeCompare` coercion precedes locale resolution.
[Node Collator options](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-collator.cc#L292)

An observed Collator constructor or formatter uses the realm's lazy
native constructor and prototype. Collator instances use the shared
traced private-element storage for their comparison configuration,
reported locale, and cached bound comparison function. The resolved
locale keeps the negotiated extension fields, while effective ICU
attributes drive comparison and the remaining resolved options.
Ordinary property operations observe mutations on the materialized
constructor and prototype.
The ordinary String localeCompare descriptor uses the same Collator
provider as the guarded call path. Saved methods preserve their identity,
and the runtime checks the receiver before converting either string.
Boxed receivers use the guarded path only when ordinary lookup returns
the native method. Other callable results use compiled generic dispatch.
String locale uppercase converts the receiver first and selects the first
requested locale. An empty locale list uses the ICU host default and
explicit or implicit undefined uses the root mapping. It uses ICU's locale mappings
for Turkish, Azerbaijani, Lithuanian and Greek and root mappings for
other languages. The conversion preserves UTF-16 boundaries and needs
only the alias profile and ICU common archive.
[Node locale case mapping](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/intl-objects.cc)
The front end can load the original constructor when the linked source
cannot reach the global object or write the Intl binding. Reflection on
the materialized constructor and its instances uses the ordinary object
runtime. Constructor or method arguments with spread use materialized
functions and the shared native iterator and invocation paths. Dynamic
source and external native links still require the general Intl namespace
implementation. Named reads through an unshadowed globalThis or global
use the same closed-world proof. The proof also establishes presence for
`typeof Intl` and for optional reads and calls on named native functions.
Bare qualified access, mutation and reflection on Intl require materialization.
[Node DateTimeFormat](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-date-time-format.cc) ·
[Node environment updates](https://github.com/nodejs/node/blob/v26.13.1/src/node_env_var.cc)

The driver selects one data object containing every needed service's
resources for the requested locale profile. A single-service program uses
its standalone object. Canonicalization uses locale aliases in these bundles.
The backend collects primitive locale demand after slot promotion and
canonicalization so method names folded from concatenations and template
literals retain the same providers as literal method names.
The backend selects provider archives and data from surviving references
after LLVM internalization and dead-code elimination. A service emitted in
an unreachable JavaScript function carries no provider dependency.

The immediate en-US PluralRules `select` path uses the numeric data profile
for rounding and CLDR plural rules. Literal options select cardinal or
ordinal rules and set precision before the provider reads ICU's formatted
decimal operands. This preserves both rounding and fraction scale. The
service body links independently of the NumberFormat adapter.
Runtime PluralRules selection negotiates against its own advertised
locale set, including regional rules such as Portuguese in Portugal.
The number profile adds a 637-byte full PluralRules locale table. The
native option parser shares NumberFormat's precision and rounding and
applies scientific, engineering or compact notation before category
selection. Constructor option reads and numeric input coercion retain
their order.
Observed PluralRules objects use private native configuration slots.
The same ICU precision and notation apply to both endpoints in
`selectRange`, which reads the locale's CLDR range rule from the formatted
operands. `resolvedOptions` creates a fresh sorted category array and
reports the active digit criteria.
[Node PluralRules](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-plural-rules.cc)

Immediate default en-US RelativeTimeFormat uses the same numeric bundle.
The adapter applies ICU's locale grouping threshold. Unobservable literal
options select long, short or narrow styles and can request ICU's relative
terms. The runtime preserves coercion order and validates the complete UTF-16
unit string before dispatching to ICU.
[Node RelativeTimeFormat](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-relative-time-format.cc)

RelativeTimeFormat accepts runtime locale lists and options. Its data
patterns still share the numeric package, but its advertised locales use
the date profile table, which matches the pinned V8 constructor. The
constructor reads localeMatcher and numberingSystem before resolution,
and style and numeric before the format arguments. The compiler keeps
the resolved locale and style flags as separate native values.
`formatToParts` uses the same ICU formatter and visits its number fields
in order. It splits integer spans at group marks and publishes the text
between number fields as literals. The runtime creates each part's
ordinary data properties and only adds the singular unit to number parts.
Observable RelativeTimeFormat instances use the same traced realm roots,
private slots and ordinary methods as ListFormat. The effective numbering
selection stays separate from the public locale returned by
`resolvedOptions`, which retains an accepted request extension when an
explicit option does not replace it.

Immediate en-US Segmenter `segment(input).containing(index)` uses ICU
grapheme, word, or sentence boundaries and explicitly moves a trailing
surrogate index to its code point's start. Constructor option reads precede
the segment input expression, and input coercion precedes any `containing`
arguments. Only the result record is materialized. Word granularity adds
`isWordLike` based on the ICU rule status at the end boundary. The
provider keeps break rules and dictionaries in a separate service profile.
The en-US package occupies 4,247,616 bytes of data. It includes NFKC data
and Japanese phrase parameters because ICU's CJK dictionary initializes
both even for an en-US word iterator.
[Node Segments](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-segments.cc) ·
[ICU dictionary break engine](https://github.com/unicode-org/icu/blob/release-78.3/icu4c/source/common/dictbe.cpp)

Runtime Segmenter calls use the same break engine with the selected
locale. Segmenter advertises the pinned Node general locale set and
ignores Unicode extension keys during resolution. The native path
canonicalizes the list and reads localeMatcher before resolving the
locale. It then reads granularity before evaluating the segment input.
The full data profile uses 4,259,072 bytes of ICU data and a 5,710-byte
locale table. The en-US profile's locale table is eight bytes.
Observed Segmenter instances and Segments use private slots. Each
Segment Iterator owns an independent ICU cursor and traces the original
UTF-16 string it borrows. It closes the cursor at exhaustion. The
collector closes an abandoned cursor before sweeping that string.
Iterator results use the ordinary iterator protocol and prototype.
[Node Segmenter](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-segmenter.cc)

Immediate en-US ListFormat reuses the ordinary synchronous iterator
and abrupt-close helpers. The collected strings remain in a native vector
until ICU formats them. Its patterns are in the common locale resources of
the numeric package and the ListFormat body links separately. The frontend
evaluates the constructor arguments and then reads localeMatcher, type and
style in order before it evaluates the format arguments. DisplayNames uses
the same native string-option reader. `formatToParts` reads ICU's ordered
list field positions and materializes the result array and part objects.
Empty elements make no part and stay included in the surrounding literals.
Runtime locale requests use a ListFormat-specific availability table in
the number profile. The native path canonicalizes the requested list,
reads localeMatcher, resolves the base locale, and then reads type and
style before evaluating the format arguments. ListFormat ignores Unicode
extension attributes. Its supportedLocalesOf returns canonical requested
tags, including extensions, through the same prefix matcher. The
ListFormat locale table adds 4,373 bytes when referenced.
Observable ListFormat constructors, prototypes and instances use realm roots,
ordinary property definitions and the same private slot access as Collator.
Saved format methods brand-check their receiver and continue to call the
native formatter after replacement. Prototype observation selects ordinary
dispatch and leaves closed-world immediate calls in scalar form.
[ECMA-402 StringListFromIterable](https://tc39.es/ecma402/#sec-stringlistfromiterable) ·
[Node ListFormat](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-list-format.cc)

Immediate en-US DisplayNames keeps resolved constructor options in a
native scalar. The ordinary property and conversion runtime reads the
options in specification order before evaluating arguments to `of`. The
adapter handles all six code categories, including Node's currency
fallback and calendar aliases, with a separate display-resource profile.
Runtime locale lists use the DisplayNames calendar-capable locale table.
The constructor resolves the locale after reading localeMatcher and
before reading style, type, fallback and languageDisplay. Observed
instances store the effective locale, ICU's reported locale and the
scalar options in private slots. The full package uses 11,807,088 bytes
of ICU data and a 5,698-byte locale table. The en-US package uses
1,294,512 bytes of ICU data and an eight-byte locale table.
[Node DisplayNames](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/objects/js-display-names.cc)

## Temporal

Use the pinned Node 26.13.1 `temporal_capi` version as the native date and time
kernel. Keep the Temporal namespace and each constructor as ordinary realm
values, with the existing constructor, accessor and internal-slot handling.
Runtime C owns JavaScript objects, ordered property reads and numeric or
string conversion. The provider handles validation, arithmetic and parsing
behind its C ABI.

Build the no_std provider to LLVM bitcode with panic abort and the
float64-representable Duration configuration from the Node build. Link the
provider into the program and runtime module when a reachable program
can observe Temporal. The first slice implements the namespace and
Duration. Computed or escaping realm access can expose the binding. When the
compiler requires provider code, whole-runtime linking lets LLVM optimize
across the C and Rust ABI. A precompiled-runtime build (unoptimized builds
and the test runners) instead links a precompiled runtime variant that
already contains the adapter and the native provider, so Temporal demand
does not force a whole-runtime compile. An executable with no Temporal
demand omits the provider entirely, including its module flags.

Duration saves the ten numeric fields inline in its branded runtime
object. Provider results transfer their numeric values to the runtime
and the C adapter releases the native result. Prototype, realm and brand
operations continue to use the shared runtime machinery.

Instant stores the provider's exact epoch-nanosecond representation inline
and uses runtime BigInt coercion and boxing. Its methods return Duration
for differences. A separate link feature retains Instant for direct
references, computed access and escaped namespaces. Literal Duration-only
access can omit Instant. UTC and fixed-offset Instant formatting use the
same provider without a zone-data resource.

PlainTime keeps six time fields inline. It shares Duration conversion,
difference and rounding option reads with Instant and uses its own link
feature. The C adapter reads JavaScript fields before applying overflow,
so arbitrarily large Numbers can be constrained without wrapping at the
narrower C ABI.

PlainDate stores ISO year, month and day inline and uses a separate link
feature. The pinned provider resolves ISO month codes, calendar arithmetic,
week fields and display annotations. Ordered property reads and positive
integer conversion happen before the C ABI receives a partial date.

Named time zones use the Node ICU bundle's `zoneinfo64.res` through
`ZoneInfo64TzdbProvider`. Keep the zone resource independent of the Duration
slice. The source and version are shared with Date and Intl.

## Runtime and implementation order

Keep service adapters in runtime C. Use the shared object layout, brand
checks, descriptor installation, intrinsics and completion handling. The
realm's Intl binding and method properties are replaceable. Guard direct
calls with the ordinary dependency mechanism and use compiled generic
dispatch on a miss. Keep formatter state native when it cannot escape.
Materialized formatter objects carry native state and participate in
ordinary prototype and lifetime rules. Use length-delimited UTF-16 to
preserve NULs and unpaired surrogates. Run option reads and coercions in
specification order, including reentrant or throwing operations. Model
bound format and compare functions with their specified identity, name,
length and receiver behavior.

1. Implement shared locale canonicalization and negotiation, and the
   NumberFormat decimal path used by Number and BigInt locale methods.
   Pass mathematical values through without losing signed zero or precision
   for exact decimal strings and BigInts. Extend the same service to styles,
   parts, ranges, rounding and resolved options.
2. Implement DateTimeFormat and Date locale methods together. Match Node's
   skeleton selection, hour cycles, calendars, time-zone canonicalization,
   range and part output. Replace the provisional Date locale formatting.
3. Implement Collator and localeCompare together. Share locale resolution,
   handle usage, sensitivity and Unicode extensions, and keep only the
   comparison sign observable. Implement all four forms of Unicode string
   normalization using the same pinned Unicode version.
4. Add PluralRules, RelativeTimeFormat, ListFormat, Segmenter, Locale and
   DisplayNames. Reuse locale/options code and the same materialized
   intrinsic and lifetime mechanisms.

Use Node differential fixtures for locale fallback and explicit host
defaults, formatting options, coercion order, mutable and saved built-ins,
and UTF-16 edge cases. Use FileCheck for native entries and service
retention. Check both runtime-link modes and value encodings in CI. Check an
unrelated executable for an absent ICU dependency and measure incremental
linked size for each service and profile. Report the affected Test262
directories and corpus blockers per implementation PR.
