# Test262 execution gaps

[Full Test262 execution run 46450690458](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46450690458)
tested compiler `cd6525652258` at `-O2` against Test262 `4e4505c343d6`.
All 32 JSON partitions are represented. The newer
[run 46457477700](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46457477700)
was canceled before uploading any execution reports.

| Outcome | Variants |
| --- | ---: |
| Pass | 67,053 |
| Compile unsupported | 21,656 |
| Other failures | 5,982 |
| Crash | 1 |
| Timeout | 11 |
| **Total** | **94,703** |

Counts describe the **first blocker** for each execution variant.
A repair can expose a later one. The runner preserves exact unsupported
message totals and per-variant details for other failures. It omits
the variant IDs behind unsupported messages and truncates other failure
details at 500 characters. Runtime classifications use the first observed
failure and source evidence where available. Generic assertion, exception
and exit buckets require more evidence to name a root cause. They remain
in the accounting.

## Highest-count shared fixes

| First blocker | Variants | Shared implementation seam |
| --- | ---: | --- |
| Temporal global unsupported | 13,402 | Native Temporal calendar, time-zone and object contracts |
| String code point and code unit construction | 994 | Native String static methods and checked UTF-16 construction |
| Explicit resource management syntax and globals | 812 | Dispose stacks and completion handling |
| Atomics global unsupported | 782 | Integer-indexed access and native memory ordering |
| Legacy block function declaration rejected | 476 | Annex B declaration instantiation and lexical/var slots |
| URI globals unsupported | 342 | Shared UTF-16 validation and percent-encoded UTF-8 conversion |
| `with` unsupported | 340 | Object environment lookup and receiver selection |
| Tagged templates unsupported | 225 | Per-site template object identity and normal call lowering |

Native String construction has 906 failures observed as an undefined
`.apply` receiver while building Unicode RegExp fixtures and 88 explicitly
reporting missing `String.fromCharCode`. The pinned harness calls
`String.fromCodePoint.apply` before the matcher runs.
[Fixture](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/RegExp/property-escapes/generated/General_Category_-_Currency_Symbol.js),
[harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/regExpUtils.js).

The runtime count also includes 540 failures with a missing `$262`
binding in detach or transfer tests. [PR #230](https://github.com/Rajaniraiyn/tsllvm/pull/230)
added the detachment hook after this snapshot. Re-measure this group before
assigning it to runtime work.

The resizable-buffer exemplar reads `BYTES_PER_ELEMENT` from an undefined
constructor. Its harness catches a failure while creating subclasses with a
dynamically assembled Function body, then adds the returned values to the
constructor list. Check this path against the current dynamic-source profile
before changing binary-data semantics.
[Pinned harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/resizableArrayBufferUtils.js).

The compound-assignment tests expect object keys to be coerced once. The
pinned Node v26.13.1 oracle coerces an object key twice in a direct
`target[key] += 1` probe. These 30 variants expose a difference between the
oracle and the pinned Test262 expectation.
[Pinned Test262 example](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/expressions/compound-assignment/left-hand-side-property-reference-topropertykey-once-mod.js).

## Compile blockers by diagnostic

| Diagnostic | Variants |
| --- | ---: |
| the global `Temporal` | 13,402 |
| the global `Atomics` | 782 |
| function declarations inside blocks | 476 |
| with | 340 |
| `using` declarations | 249 |
| the global `AsyncDisposableStack` | 236 |
| tagged templates | 225 |
| assignment to an undeclared variable | 201 |
| the global `DisposableStack` | 196 |
| import attributes or phased imports | 131 |
| the global `decodeURI` | 116 |
| the global `SuppressedError` | 114 |
| the global `decodeURIComponent` | 110 |
| optional chaining | 106 |
| the global `encodeURI` | 58 |
| the global `encodeURIComponent` | 58 |
| the global `unescape` | 36 |
| the global `escape` | 30 |
| ambient or decorated classes | 26 |
| `using` declarations in for-of | 17 |
| assignment to an unmodeled `arguments` binding | 12 |
| class method decorators | 8 |
| class auto-accessors | 8 |
| import.meta escaping as a value | 5 |
| BigInt property keys | 4 |
| RegExp buffer assertions | 2 |
| BigInt class property keys | 2 |
| for-in declarations with an initializer | 1 |

## Runtime and other failures by first reported behavior

| First behavior or confirmed blocker | Variants |
| --- | ---: |
| Missing String.fromCodePoint in Unicode string fixture construction | 906 |
| Snapshot predates the Test262 ArrayBuffer detachment hook | 540 |
| Other assertion at first observable difference | 529 |
| Unexpected nullish property access or object coercion | 326 |
| Resizable typed-array fixture reads BYTES_PER_ELEMENT from undefined | 278 |
| Wrong thrown value or error type | 276 |
| Test262 host binding missing, requested hook unconfirmed | 223 |
| Expected exception absent | 210 |
| Missing Array.fromAsync | 160 |
| Unexpected non-callable or non-constructable value | 151 |
| Missing Annex B HTML String methods | 138 |
| Unexpected unbound identifier | 106 |
| Missing String.fromCharCode | 88 |
| Missing immutable ArrayBuffer creation methods | 72 |
| Missing Promise.allKeyed | 72 |
| Missing Iterator.zipKeyed | 70 |
| Missing Promise.allSettledKeyed | 68 |
| Missing Iterator.prototype.windows | 58 |
| Missing Iterator.prototype.chunks | 56 |
| Missing Iterator.zip | 54 |
| Missing Array.prototype.toSpliced | 52 |
| Other first observable runtime difference | 49 |
| Missing Iterator.prototype.includes | 48 |
| Unhandled Promise rejection before test completion | 48 |
| Missing Array.prototype.copyWithin | 46 |
| Missing Object.fromEntries | 36 |
| Private method name missing its private identifier | 36 |
| Missing RegExp.escape | 32 |
| Compound assignment key coercion differs between Test262 and Node | 30 |
| Missing Array.prototype.with | 30 |
| Missing String.raw | 28 |
| Missing Array.prototype.toReversed | 26 |
| Other compiler diagnostic | 26 |
| Runner misses thrown Test262Error instances formatted as objects | 26 |
| Missing Iterator.prototype.join | 20 |
| Missing Object.prototype.__lookupGetter__ | 18 |
| Missing Object.prototype.__lookupSetter__ | 18 |
| Missing Math.sumPrecise | 14 |
| Missing Object.prototype.__defineGetter__ | 14 |
| Missing Object.prototype.__defineSetter__ | 14 |
| Missing Error.isError | 10 |
| Missing String.prototype.isWellFormed | 10 |
| Missing String.prototype.toWellFormed | 10 |
| Unresolved runtime timeout | 9 |
| Synchronous throw where an asynchronous rejection is expected | 8 |
| Harness async flag handshake | 6 |
| Runtime negative returns the wrong completion | 3 |
| Unresolved compile timeout | 2 |
| Module resolution negative reaches execution | 1 |
| Unresolved runtime crash | 1 |

## Excluded ownership areas

Counts use the diagnostic or first observed behavior. They cover exclusions
that can be identified from the report. A generic failure may need a source
trace to establish ownership.

| Area | Variants |
| --- | ---: |
| Intl | 2,840 |
| Async modules | 1,388 |
| realm host and ShadowRealm | 479 |
| RegExp constructor | 448 |
| dynamic Function/eval | 224 |
| Dynamic source | 92 |
| dynamic RegExp | 82 |
| Error.stack | 64 |
| Dynamic RegExp | 24 |
| CommonJS | 5 |
| async modules | 1 |

The tables account for 22,003 in-scope or unassigned variants and
5,647 identifiable exclusions. Refresh from all 32 shards after each
merge batch and compare first-blocker counts before attributing pass gains.
