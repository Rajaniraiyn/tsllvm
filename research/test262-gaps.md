# Test262 execution gaps

The [latest full run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46593476868)
tested compiler `e130a3dd089e` at `-O2` against Test262 `4e4505c343d6`.
All 32 JSON partitions cover the same 94,703 variant IDs. Compared with the
preceding report, 2,446 variants gained pass status and two lost it.
The net gain from the original run is 6,446 passes.
[Preceding run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46496451622),
[original run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46450690458).

| Outcome | Original | Preceding | Latest |
| --- | ---: | ---: | ---: |
| Pass | 67,053 | 71,055 | 73,499 |
| Compile unsupported | 21,656 | 20,249 | 18,395 |
| Other failure | 5,982 | 3,386 | 2,804 |
| Crash | 1 | 1 | 1 |
| Timeout | 11 | 12 | 4 |
| **Total** | **94,703** | **94,703** | **94,703** |

Both lost variants are `staging/sm/String/thisv-error.js`. A null receiver
at String.prototype.localeCompare produced a RangeError where Test262
expects TypeError. Both are baseline regressions on the Intl path. The
previous report's two baseline timeouts in the Date offset harness passed
in the latest run. [Date offset cache change](https://github.com/Rajaniraiyn/tsllvm/pull/387).

Each failed variant contributes once, at the first blocker the runner
reports. Compile rows use diagnostic messages. Shared harness code can
produce those diagnostics before the code under test is reached. Runtime
observations use assertion messages and thrown values, with pinned fixture
source where it identifies the operation. The report truncates runtime
details at 500 characters, so some signatures establish only the observed
failure.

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
- All 200 undeclared-assignment diagnostics are from sloppy variants.
  Octane reaches the same blocker while installing an alert hook. The
  proposed fix uses the shared realm assignment path. The 12 unmodeled
  `arguments` assignments have their own diagnostic.
  [Octane issue](https://github.com/Rajaniraiyn/tsllvm/issues/160),
  [realm writes](https://github.com/Rajaniraiyn/tsllvm/pull/467),
  [unbound arguments](https://github.com/Rajaniraiyn/tsllvm/pull/494).
- The missing Atomics global accounts for 782 variants. Namespace
  observability through aliases and reflection and dispatcher-backed waits
  are tracked together. [Atomics follow-up](https://github.com/Rajaniraiyn/tsllvm/issues/515).
- Plain block-function diagnostics fell from 486 to four after the Annex B
  lowering landed. The remaining examples include labeled function
  declarations. The post-snapshot Error.isError implementation addresses
  20 call or reflection failures in the latest report.
  [Annex B lowering](https://github.com/Rajaniraiyn/tsllvm/pull/309),
  [Error.isError](https://github.com/Rajaniraiyn/tsllvm/pull/394).
- Ten Boolean-receiver variants reach a length write on the primitive.
  The proposed Array mutator change uses the ToObject result for its
  property operations.
  [Pinned unshift probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/prototype/unshift/call-with-boolean.js),
  [mutator fix](https://github.com/Rajaniraiyn/tsllvm/pull/471).
- Some Promise combinator fixtures discard the rejecting result and assert
  iterator behavior synchronously. The report records an unhandled
  rejection at the host checkpoint. It cannot show whether each assertion
  completed before the host exited.
  [Pinned Promise.all probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Promise/all/iter-step-err-no-close.js),
  [Test262 host policy](https://github.com/Rajaniraiyn/tsllvm/pull/492).
- Ten module variants report `assert is not defined`. The runner inserts
  the assertion harness only in the staged entry. One affected fixture
  re-exports from the original entry filename. Check whether the cycle
  resolves back to the staged entry or includes the original source.
  [Main probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/module-code/instn-iee-bndng-cls.js),
  [imported fixture](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/module-code/instn-iee-bndng-cls_FIXTURE.js).
- The pinned Node oracle coerces the computed key twice in the compound
  assignment probes. Test262 expects one coercion. The oracle also closes
  the iterator on abrupt `next`, `done` or `value` in Array.fromAsync and
  Object.fromEntries. The spec propagates those completions at that point.
  [Compound-assignment probe](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/expressions/compound-assignment/left-hand-side-property-reference-topropertykey-once-mod.js),
  [Array.fromAsync spec](https://tc39.es/ecma262/2026/multipage/indexed-collections.html#sec-array.fromasync),
  [Node Array.fromAsync source](https://raw.githubusercontent.com/nodejs/node/v26.13.1/deps/v8/src/builtins/array-from-async.tq),
  [AddEntriesFromIterable spec](https://tc39.es/ecma262/2026/multipage/keyed-collections.html#sec-add-entries-from-iterable).

## Compile blockers by diagnostic

| First reported blocker | Variants |
| --- | ---: |
| the global `Temporal` | 13,442 |
| the global `Atomics` | 782 |
| with | 341 |
| assignment to an undeclared variable | 200 |
| RegExp constructor pattern syntax error (Invalid regular expression: Unknown modifiers) | 120 |
| RegExp constructor pattern syntax error (Invalid regular expression: Character class atom range out of order) | 86 |
| import attributes or phased imports | 35 |
| eval syntax diagnostic: Unterminated regular expression | 34 |
| ambient or decorated classes | 26 |
| the global `Temporal` referenced by shared property-observer harness | 24 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid modifiers) | 20 |
| assignment to an unmodeled `arguments` binding | 12 |
| RegExp constructor pattern syntax error (Invalid regular expression: Duplicated modifier) | 12 |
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
| function declarations inside blocks | 4 |
| RegExp constructor pattern syntax error (Invalid regular expression: Could not parse the entire pattern) | 4 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid class atom) | 4 |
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
| RegExp constructor pattern syntax error (Invalid regular expression: Empty modifiers) | 2 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid extended atom escape) | 2 |
| RegExp constructor pattern syntax error (Invalid regular expression: Invalid indexed reference) | 2 |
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
| Missing Object.fromEntries at call or reflection | 52 |
| Test262 host lacks callable IsHTMLDDA | 50 |
| Unhandled Promise rejection at host checkpoint | 42 |
| Computed compound assignment converts key twice (matches Node) | 30 |
| Missing Error.isError at call or reflection | 20 |
| Harness cannot request garbage collection | 18 |
| Missing Date.prototype.toTemporalInstant at call or reflection | 12 |
| Array mutator writes length on an unboxed Boolean receiver | 10 |
| Module probe fails to resolve harness `assert` | 10 |
| Uncaught SuppressedError from disposal | 10 |

## Runtime failures grouped by observed symptom

| First reported blocker | Variants |
| --- | ---: |
| Other assertion or thrown Test262Error | 304 |
| Assertion observed no exception | 222 |
| Property access or conversion used a nullish value | 111 |
| Other uncaught value or runtime mismatch | 34 |
| Runtime call or construction reached a non-callable value | 26 |
| Runtime reference reached an unbound identifier | 18 |
| Assertion observed a different exception type | 7 |

## Other compile failures, crashes and timeouts

| First reported blocker | Variants |
| --- | ---: |
| Module resolution negative receives another diagnostic | 8 |
| Parser rejects Annex B call-expression assignment target | 7 |
| timeout: compile | 2 |
| timeout: runtime (runtime) | 2 |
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
| Intl | 1,935 |
| Async modules and dynamic import | 1,161 |
| Policy-limited Function and eval | 660 |
| Realms and ShadowRealm | 124 |
| RegExp runtime recompilation | 62 |
| Error.stack | 42 |
| CommonJS | 5 |

The tables account for 16,412 in-scope or unassigned failures, 803 variants
covering features absent in the oracle, and 3,989 identifiable ownership
exclusions.
