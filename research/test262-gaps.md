# Test262 execution gaps

[Full Test262 execution run 46479523138](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46479523138)
tested compiler `5f3402799621` at `-O2` against Test262 `4e4505c343d6`.
All 32 JSON partitions are represented.
The preceding [full run 46450690458](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46450690458)
recorded 67,053 passes. The same execution variants recorded 3,260
new passes and 4 lost passes. This change includes all intervening
merges.

| Outcome | Previous | Current |
| --- | ---: | ---: |
| Pass | 67,053 | 70,309 |
| Compile unsupported | 21,656 | 20,795 |
| Other failures | 5,982 | 3,584 |
| Crash | 1 | 1 |
| Timeout | 11 | 14 |
| **Total** | **94,703** | **94,703** |

Counts describe the first reported blocker for each variant. Unsupported
diagnostics include exact messages and variant IDs. Runtime failure
details are capped at 500 characters. Generic runtime rows record the first
reported behavior and require source tracing to establish their root cause.
A fix can expose a later blocker.

## What changed

The missing String construction, URI globals, and SuppressedError blockers
from the previous report disappeared. The `$262` detachment harness and
private method-name blockers also cleared after independent changes.
All 906 previously identified Unicode RegExp fixture failures now pass.
[String construction](https://github.com/Rajaniraiyn/tsllvm/pull/288),
[URI globals](https://github.com/Rajaniraiyn/tsllvm/pull/296),
[SuppressedError](https://github.com/Rajaniraiyn/tsllvm/pull/291),
[detachment hook](https://github.com/Rajaniraiyn/tsllvm/pull/230),
[private method names](https://github.com/Rajaniraiyn/tsllvm/pull/123).

The four lost passes are Date daylight-saving offset cache cases. The
`1-of-8:strict`, `2-of-8:strict`, `5-of-8:sloppy`, and `8-of-8:sloppy`
variants hit the five-second execution timeout. The reports contain no
semantic mismatch for them.

The resizable-buffer exemplar fails in fixture setup. The pinned harness
catches a failure while constructing subclasses from dynamically assembled
Function bodies, then appends the returned values to its constructor list.
Treat this as the strongest lead for the `BYTES_PER_ELEMENT` signature while
checking other paths before changing binary-data semantics.
[Pinned resizable-buffer harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/resizableArrayBufferUtils.js).

The SpiderMonkey TypedArray harness publishes constructor lists through
script `this`. The front end compiles the subsequent free identifier as an
unbound name even though the script can observe the realm.
[Pinned TypedArray harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/sm/non262-TypedArray-shell.js),
[global lookup change](https://github.com/Rajaniraiyn/tsllvm/pull/357).

The compound-assignment tests expect a single object-key coercion. The
pinned Node v26.13.1 oracle coerces the key twice in a direct
`target[key] += 1` probe. Fixing this bucket requires an oracle decision.
[Pinned Test262 example](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/expressions/compound-assignment/left-hand-side-property-reference-topropertykey-once-mod.js).

## Compile blockers by diagnostic

| First reported blocker | Variants |
| --- | ---: |
| the global `Temporal` | 13,402 |
| the global `Atomics` | 782 |
| function declarations inside blocks | 486 |
| with | 340 |
| `using` declarations | 261 |
| the global `AsyncDisposableStack` | 238 |
| tagged templates | 225 |
| assignment to an undeclared variable | 200 |
| the global `DisposableStack` | 198 |
| import attributes or phased imports | 131 |
| optional chaining | 106 |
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

| First reported blocker | Variants |
| --- | ---: |
| Other assertion at first observable difference | 421 |
| Resizable typed-array fixture reads BYTES_PER_ELEMENT from undefined | 344 |
| Wrong thrown value or error type | 167 |
| Missing Annex B HTML String methods | 164 |
| Missing Array.fromAsync | 164 |
| Expected exception absent | 142 |
| Unexpected non-callable or non-constructable value | 99 |
| Unexpected nullish property access or object coercion | 90 |
| Other first observable runtime difference | 86 |
| Unexpected unbound identifier | 64 |
| SpiderMonkey TypedArray harness globals published through script this | 60 |
| Missing Array.prototype.copyWithin | 50 |
| Unhandled Promise rejection before test completion | 48 |
| Missing Object.fromEntries | 40 |
| Missing RegExp.escape | 40 |
| Missing String.raw | 32 |
| Compound assignment key coercion differs between Test262 and Node | 30 |
| Other compiler diagnostic | 26 |
| Runner misses thrown Test262Error instances formatted as objects | 26 |
| Missing Promise.try | 24 |
| Missing Object.prototype.__lookupGetter__ | 22 |
| Missing Object.prototype.__lookupSetter__ | 22 |
| Missing Error.isError | 20 |
| Missing Math.sumPrecise | 18 |
| Missing Object.prototype.__defineGetter__ | 18 |
| Missing Object.prototype.__defineSetter__ | 18 |
| Missing Date.prototype.toTemporalInstant | 16 |
| Missing String.prototype.isWellFormed | 14 |
| Missing String.prototype.toWellFormed | 14 |
| Unresolved runtime timeout | 12 |
| Harness async flag handshake | 6 |
| Runtime negative returns the wrong completion | 3 |
| Missing AsyncDisposableStack | 2 |
| Missing DisposableStack | 2 |
| Unresolved compile timeout | 2 |
| Module resolution negative reaches execution | 1 |
| Unresolved runtime crash | 1 |

## Features absent in Node v26.13.1

These Test262 cases exercise APIs the pinned differential oracle does not
expose. The rows still count toward the suite totals.

| First reported blocker | Variants |
| --- | ---: |
| Missing immutable ArrayBuffer creation methods | 106 |
| Missing Promise.allKeyed | 80 |
| Missing Iterator.zipKeyed | 76 |
| Missing Promise.allSettledKeyed | 76 |
| Missing Iterator.prototype.windows | 64 |
| Missing Iterator.prototype.chunks | 62 |
| Missing Iterator.zip | 60 |
| Missing Iterator.prototype.includes | 54 |
| Missing Iterator.prototype.join | 24 |

## Excluded ownership areas

| First reported blocker | Variants |
| --- | ---: |
| Intl | 2,840 |
| Async modules | 1,140 |
| Dynamic Function and eval | 477 |
| Dynamic RegExp | 284 |
| Realm host and ShadowRealm | 118 |
| Error.stack | 100 |
| CommonJS | 5 |

The tables account for 18,828 in-scope or unassigned variants, 602 variants
covering features absent in the oracle, and 4,964 identifiable ownership
exclusions. The next full run should use the same pinned Test262 revision
to compare variant IDs and first blockers after the next merge batch.
