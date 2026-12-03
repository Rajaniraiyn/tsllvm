# Test262 execution gaps

The [current blocker report](blocker-report.md) ranks newer CI evidence and the
real-package corpus. This page records the earlier full-run investigation.

The latest full report tested compiler `b35c873f` at `-O2` against Test262
`4e4505c343d6`. All 32 JSON partitions cover the same 94,703 variant IDs as
the preceding report. Three variants gained pass status and 38 lost it.
The net gain from the original run is 6,804 passes.
[Latest full run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46645806549),
[preceding full run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46636542177),
[original full run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46450690458).

| Outcome | Original | Preceding | Latest |
| --- | ---: | ---: | ---: |
| Pass | 67,053 | 73,892 | 73,857 |
| Compile unsupported | 21,656 | 18,153 | 18,153 |
| Other failure | 5,982 | 2,640 | 2,677 |
| Crash | 1 | 1 | 1 |
| Timeout | 11 | 17 | 15 |
| **Total** | **94,703** | **94,703** | **94,703** |

The latest run restored `instn-iee-err-circular-as.js:module` and passed both
sparse array variants that previously timed out. All 38 losses are excluded
Intl DisplayNames cases. The compiler requests a combined
`collator,display/all/icudt78.o` file that the pinned provider artifact lacks.
The expected-pass baseline held. [Raw companion fix](https://github.com/Rajaniraiyn/tsllvm/pull/617),
[sparse growth fix](https://github.com/Rajaniraiyn/tsllvm/pull/607),
[Intl provider issue](https://github.com/Rajaniraiyn/tsllvm/issues/622).

The earlier full run that included the shared sort comparator gained
three assignment variants and lost none. The following snapshot passed ten
thrower integrity variants and ten cyclic harness variants, and exposed
the missing raw companion now verified above.
[Full-run report](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46627782227),
[shared sort comparator](https://github.com/Rajaniraiyn/tsllvm/pull/540),
[assignment fix](https://github.com/Rajaniraiyn/tsllvm/pull/568),
[thrower fix](https://github.com/Rajaniraiyn/tsllvm/pull/576),
[fixture staging fix](https://github.com/Rajaniraiyn/tsllvm/pull/598).

Each failed variant contributes once at its first reported blocker.
Compile rows use diagnostic messages. Shared harness code can produce those
messages before execution reaches the operation under test. Runtime rows
use the first assertion or thrown value and refer to pinned fixture source
where it identifies the operation. The runner truncates runtime details to
500 characters. The remaining ambiguous observations retain that uncertainty.

## Shared causes worth tracking

- The missing Temporal global accounts for 13,466 diagnostics. Eighteen
  Array.fromAsync variants and six Iterator.from variants use only the
  shared helper's property observer. Eager compilation of the helper
  reaches Temporal before those variants can exercise the operation.
  [Temporal harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/temporalHelpers.js),
  [Array.fromAsync probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/fromAsync/asyncitems-arraylike-promise.js),
  [Iterator.from probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Iterator/from/get-return-method-when-call-return.js).
- Every one of the 358 `BYTES_PER_ELEMENT` reads from undefined uses the
  resizable buffer harness and consumes its subclass constructor lists.
  The harness catches a failure while constructing subclasses from
  dynamically assembled Function bodies and appends undefined to its lists.
  Those variants are counted under the dynamic Function policy exclusion.
  [Resizable buffer harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/resizableArrayBufferUtils.js).
- Of the 200 variants previously blocked by undeclared assignment, 196
  passed and four reached a `with` diagnostic. All 42 variants previously
  stopped at the unhandled-rejection checkpoint passed, as did all ten
  Boolean-receiver Array mutators blocked on writing length.
  [Realm writes](https://github.com/Rajaniraiyn/tsllvm/pull/467),
  [Test262 host policy](https://github.com/Rajaniraiyn/tsllvm/pull/492),
  [Array mutator boxing](https://github.com/Rajaniraiyn/tsllvm/pull/471).
- The missing Atomics global accounts for 782 variants. Namespace
  observability through aliases and reflection and dispatcher-backed waits
  are tracked together. [Atomics follow-up](https://github.com/Rajaniraiyn/tsllvm/issues/515).
- The thrower integrity fix passed eight core variants and two SpiderMonkey
  staging variants. The remaining Function.prototype accessor work needs
  legacy caller observations. [Realm thrower fix](https://github.com/Rajaniraiyn/tsllvm/pull/576),
  [prototype accessor issue](https://github.com/Rajaniraiyn/tsllvm/issues/585).
- Cyclic fixture staging reached the harness in all ten variants previously
  blocked on `assert`. Nine passed. The tenth now reports that the module
  namespace is missing its own symbol keys. The same staging change repaired
  the missing `$DONE` binding in the dynamic-import DFS variant.
  [Staging fix](https://github.com/Rajaniraiyn/tsllvm/pull/598),
  [namespace symbol issue](https://github.com/Rajaniraiyn/tsllvm/issues/618).
- The two exponentially growing Array index variants passed at `-O2`.
  The runtime checks the occupied slots before growing dense storage and
  converts sparse spans to the existing dictionary format.
  [Sparse growth fix](https://github.com/Rajaniraiyn/tsllvm/pull/607),
  [Array index probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/S15.4_A1.1_T10.js).
- One namespace re-export variant reaches a raw companion that calls
  `assert`. The source now resolves and the companion needs access to
  the assertion harness installed for the entry.
  [Namespace re-export probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/module-code/ambiguous-export-bindings/namespace-unambiguous-if-export-star-as-from-and-import-star-as-and-export.js).
- The pinned Node oracle coerces the computed key twice in the compound
  assignment probes. Test262 expects one coercion. The oracle also closes
  the iterator on abrupt `next`, `done` or `value` in Array.fromAsync and
  Object.fromEntries. The spec propagates those completions at that point.
  [Compound-assignment probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/expressions/compound-assignment/left-hand-side-property-reference-topropertykey-once-mod.js),
  [Array.fromAsync spec](https://tc39.es/ecma262/2026/multipage/indexed-collections.html#sec-array.fromasync),
  [Node Array.fromAsync source](https://raw.githubusercontent.com/nodejs/node/v26.13.1/deps/v8/src/builtins/array-from-async.tq),
  [AddEntriesFromIterable spec](https://tc39.es/ecma262/2026/multipage/keyed-collections.html#sec-add-entries-from-iterable).
- With a synchronous iterator that exposes a `next` getter, pinned Node
  reads it twice in `Array.fromAsync`. The specification caches it once in
  the iterator record. With an async iterator whose `return()` rejects
  after the mapper rejects, the pinned Node probe leaves the result pending.
  `AsyncIteratorClose` awaits cleanup and preserves the mapper rejection.
  [Array.fromAsync](https://tc39.es/ecma262/2026/multipage/indexed-collections.html#sec-array.fromasync) ·
  [AsyncIteratorClose](https://tc39.es/ecma262/2026/multipage/abstract-operations.html#sec-asynciteratorclose).

## Compile blockers by diagnostic

| First reported blocker | Variants |
| --- | ---: |
| the global `Temporal` | 13,442 |
| the global `Atomics` | 782 |
| with | 345 |
| RegExp constructor pattern syntax error (Invalid regular expression: Unknown modifiers) | 120 |
| RegExp constructor pattern syntax error (Invalid regular expression: Character class atom range out of order) | 86 |
| import attributes or phased imports | 35 |
| eval syntax diagnostic: Unterminated regular expression | 34 |
| ambient or decorated classes | 26 |
| the global `Temporal` referenced by shared property-observer harness | 24 |
| tagged templates in dynamically compiled source | 10 |
| class auto-accessors | 8 |
| class method decorators | 8 |
| eval syntax diagnostic: Invalid regular expression: Invalid unicode escape sequence | 8 |
| eval syntax diagnostic: The keyword 'public' is reserved | 8 |

<details>
<summary>Diagnostics with fewer than eight variants</summary>

| First reported blocker | Variants |
| --- | ---: |
| eval source containing lone surrogates | 6 |
| import.meta escaping as a value | 6 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid class atom) | 6 |
| function declarations inside blocks | 4 |
| RegExp constructor pattern syntax error (Invalid regular expression: Could not parse the entire pattern) | 4 |
| assignment to a dynamically resolved global in compiled dynamic source | 2 |
| eval syntax diagnostic: 'using' declarations are not allowed at the top level of a script | 2 |
| eval syntax diagnostic: `for await` loops are only allowed within async functions and at the top levels of modules | 2 |
| eval syntax diagnostic: A 'get' accessor must not have any formal parameters. | 2 |
| eval syntax diagnostic: Expected a semicolon or an implicit semicolon after a statement, but found none | 2 |
| eval syntax diagnostic: Expected function body | 2 |
| eval syntax diagnostic: Identifier expected. 'case' is a reserved word that cannot be used here. | 2 |
| eval syntax diagnostic: Invalid escape sequence | 2 |
| eval syntax diagnostic: Invalid regular expression: Character class range with invalid atom | 2 |
| eval syntax diagnostic: Line terminator not permitted before arrow | 2 |
| eval syntax diagnostic: Numeric separators must appear between digits | 2 |
| eval syntax diagnostic: Private identifier '#a' is not allowed in property names | 2 |
| eval syntax diagnostic: Unexpected end of file | 2 |
| eval syntax diagnostic: Unexpected private identifier | 2 |
| Function constructor syntax diagnostic: Cannot assign to this expression | 2 |
| Function constructor syntax diagnostic: Expected a semicolon or an implicit semicolon after a statement, but found none | 2 |
| Function constructor syntax diagnostic: for-of loop variable declaration may not have an initializer | 2 |
| Function constructor syntax diagnostic: Invalid assignment in object literal | 2 |
| Function constructor syntax diagnostic: Only a single declaration is allowed in a `for...in` statement | 2 |
| Function constructor syntax diagnostic: Private identifier '#f' is not allowed outside class bodies | 2 |
| RegExp buffer assertions | 2 |
| RegExp constructor pattern syntax error (Invalid regular expression: Character class range with invalid atom) | 2 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid surrogate pair) | 2 |
| eval syntax diagnostic: Invalid function declaration | 1 |
| eval syntax diagnostic: Invalid optional chain from new expression. | 1 |
| eval syntax diagnostic: The keyword 'static' is reserved | 1 |
| Function constructor syntax diagnostic: The keyword 'let' is reserved | 1 |

</details>

## Runtime failures with a named blocker

| First reported blocker | Variants |
| --- | ---: |
| Missing Array.fromAsync at call or reflection | 162 |
| Direct eval accepts arguments declarations during parameter initialization | 89 |
| Missing Object.fromEntries at call or reflection | 52 |
| Test262 host lacks callable IsHTMLDDA | 50 |
| Missing Annex B RegExp static accessor or receiver rejection | 48 |
| Primitive String-method operand invokes inherited RegExp symbol getter | 46 |
| Computed compound assignment converts key twice (matches Node) | 30 |
| Function caller and arguments properties fail to throw | 27 |
| Harness cannot request garbage collection | 18 |
| Missing Date.prototype.toTemporalInstant at call or reflection | 12 |
| Module namespace reflection misses symbol keys | 1 |
| Imported test companion cannot see the assertion harness | 1 |

## Runtime failures grouped by observed symptom

| First reported blocker | Variants |
| --- | ---: |
| Other assertion or thrown Test262Error | 157 |
| Assertion observed no exception | 84 |
| Other uncaught value, non-callable or non-constructible target, or runtime mismatch | 38 |
| Property access or conversion used a nullish value | 17 |
| Assertion observed a different exception type | 7 |
| Runtime reference reached an unbound identifier | 5 |

## Other compile failures, crashes and timeouts

| First reported blocker | Variants |
| --- | ---: |
| Module resolution negative receives another diagnostic | 7 |
| Parser rejects Annex B call-expression assignment target | 7 |
| timeout: compile | 2 |
| crash: runtime (runtime) | 1 |

## Features absent in Node v26.13.1

These APIs are absent or disabled by default in the differential oracle.
The fixtures count toward Test262 totals.

| First reported blocker | Variants |
| --- | ---: |
| Iterator window, chunk, search and join APIs | 258 |
| Promise keyed combinators | 174 |
| Iterator zip APIs | 152 |
| Deferred imports | 101 |
| Immutable ArrayBuffer APIs | 98 |
| Math.sumPrecise | 20 |

## Excluded ownership areas

| First reported blocker | Variants |
| --- | ---: |
| Intl | 1,987 |
| Async modules and dynamic import | 1,160 |
| Policy-limited Function and eval | 732 |
| Realms and ShadowRealm | 124 |
| Error.stack | 100 |
| RegExp runtime recompilation | 62 |
| CommonJS | 5 |

The tables account for 15,873 in-scope or unassigned failures, 803 variants
covering features absent in the oracle, and 4,170 ownership exclusions.
