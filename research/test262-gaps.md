# Test262 execution gaps

[Full Test262 execution run 46496451622](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46496451622)
tested compiler `c9fb20230b47` at `-O2` against Test262 `4e4505c343d6`.
All 32 JSON partitions are represented.
The preceding [full run 46479523138](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46479523138)
recorded 70,309 passes. The same execution variants recorded 748
new passes and 2 lost passes. This change includes all intervening
merges.

| Outcome | Previous | Current |
| --- | ---: | ---: |
| Pass | 70,309 | 71,055 |
| Compile unsupported | 20,795 | 20,249 |
| Other failures | 3,584 | 3,386 |
| Crash | 1 | 1 |
| Timeout | 14 | 12 |
| **Total** | **94,703** | **94,703** |

The [original run 46450690458](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46450690458)
recorded 67,053 passes, 21,656 unsupported variants, 5,982 other failures,
one crash and 11 timeouts. Across the same variant IDs, 4,005 gained pass
status and 3 lost it, for a net gain of 4,002. Two subsequent full runs are
available for follow-up. [Run 46593476868](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46593476868),
[run 46596022696](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46596022696).

Counts describe the first reported blocker for each variant. Unsupported
diagnostics give exact messages and variant IDs at compilation. Runtime
details are capped at 500 characters. Runtime buckets use source evidence
when available and retain the first reported behavior when the report is
insufficient to identify a cause.

## What changed

The compiler snapshot includes native tagged templates, DisposableStack,
lexical `using`, UTF-16 well-formed String methods, Annex B `escape` and
`unescape`, observed global reads, and Promise.try. The report predates
the loop disposal and bare Annex B branch-function merges.
[Tagged templates](https://github.com/Rajaniraiyn/tsllvm/pull/330),
[DisposableStack](https://github.com/Rajaniraiyn/tsllvm/pull/366),
[lexical using](https://github.com/Rajaniraiyn/tsllvm/pull/368),
[well-formed strings](https://github.com/Rajaniraiyn/tsllvm/pull/351),
[escape and unescape](https://github.com/Rajaniraiyn/tsllvm/pull/354),
[observed global reads](https://github.com/Rajaniraiyn/tsllvm/pull/357),
[Promise.try](https://github.com/Rajaniraiyn/tsllvm/pull/360).

These first blockers had changes on main after the tested snapshot. The
variant counts remain measurements of the snapshot until the next report.

| Snapshot blocker | Variants | Change on main |
| --- | ---: | --- |
| Sloppy block function declarations | 486 | 290 reach the diagnostic in eval probes. Bare branches in compiled code have coverage on main. [Annex B conditional functions](https://github.com/Rajaniraiyn/tsllvm/pull/309) |
| AsyncDisposableStack | 254 | 252 compile diagnostics and 2 runtime failures. [Native AsyncDisposableStack](https://github.com/Rajaniraiyn/tsllvm/pull/378) |
| Await using declarations | 167 | [Native lexical await using](https://github.com/Rajaniraiyn/tsllvm/pull/389), [loop and iterator disposal](https://github.com/Rajaniraiyn/tsllvm/pull/391) |
| Annex B HTML String methods | 164 | [Shared CreateHTML operation](https://github.com/Rajaniraiyn/tsllvm/pull/315) |
| Legacy Object prototype accessors | 80 | [Native accessor operations](https://github.com/Rajaniraiyn/tsllvm/pull/372) |
| Array copyWithin | 50 | [Indexed property moves](https://github.com/Rajaniraiyn/tsllvm/pull/316) |
| RegExp.escape | 40 | [Native text quoting](https://github.com/Rajaniraiyn/tsllvm/pull/379) |
| Error.isError | 20 | [Native brand check](https://github.com/Rajaniraiyn/tsllvm/pull/394) |

Every variant with the diagnostic `assignment to an undeclared variable`
is a sloppy variant in this report. Octane also reaches that diagnostic
while installing its alert hook. The realm-write change covers implicit
properties while preserving diagnostics for unsupported host globals.
[Corpus issue](https://github.com/Rajaniraiyn/tsllvm/issues/160),
[realm-write change](https://github.com/Rajaniraiyn/tsllvm/pull/467).

The earlier generic `using` diagnostic cleared. The new report exposes
167 variants at the more specific `await using` diagnostic and 10 at the
loop and switch context diagnostic. Nine of the 11 compiler panics occur
when an Annex B block function shares a name with an existing `var`.
The post-snapshot Annex B change fixes that missing-slot panic.
[Annex B binding fix](https://github.com/Rajaniraiyn/tsllvm/pull/309).

The runner reports two expected-pass regressions in partition 28. Both are
five-second execution timeouts in the Date offset stress harness. The harness
repeats an exhaustive sequence of dates and compares each returned offset
against a previously computed value. All eight wide shards passed on the
native offset-cache change. The `6-of-8:strict` variant ran in 2.32 seconds.
[Pinned Date harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/sm/non262-Date-shell.js),
[Date cache change](https://github.com/Rajaniraiyn/tsllvm/pull/387),
[wide run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46501099481).

## Root-cause evidence

- The missing Temporal global also blocks unrelated probes through eager
  compilation of `temporalHelpers.js`. Eighteen Array.fromAsync variants and
  six Iterator.from variants use the helper's property observer, which
  wraps reads and calls for the assertion log. Those 24 variants measure a
  harness dependency on Temporal. Their builtin behaviors remain unmeasured
  in this snapshot.
  [Pinned common harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/temporalHelpers.js),
  [Array.fromAsync exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/fromAsync/asyncitems-arraylike-promise.js),
  [Iterator.from exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Iterator/from/get-return-method-when-call-return.js).
- In the resizable-buffer exemplar, the harness catches a failure while
  constructing subclasses from dynamically assembled Function bodies and
  appends the returned values to its constructor list. The first reported
  observation is a read of `BYTES_PER_ELEMENT` from undefined. Other paths
  with the same symptom still need source tracing.
  [Pinned resizable-buffer harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/resizableArrayBufferUtils.js).
- Runtime-negative HTML comment and line-terminator cases intentionally throw
  an instance constructed by the Test262 harness. The runner expected the
  native Error spelling and classified the uncaught object as a failure.
  [Pinned harness constructor](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/sta.js),
  [runner correction](https://github.com/Rajaniraiyn/tsllvm/pull/392).
- The Array callback receiver exemplar adds elements on Boolean.prototype
  and calls `reduceRight` on a Boolean primitive. The callback expects a
  Boolean wrapper. The native visitor passed the primitive itself.
  [Pinned Test262 exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/prototype/reduceRight/15.4.4.22-1-3.js),
  [shared Array callback fix](https://github.com/Rajaniraiyn/tsllvm/pull/396).
- Ten Boolean-receiver variants reach the length write in Array push, pop,
  shift, unshift or splice. The native method passed the primitive to the
  property setter. These methods run their property operations on the
  ToObject result.
  [Pinned unshift exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/prototype/unshift/call-with-boolean.js),
  [shared mutator fix](https://github.com/Rajaniraiyn/tsllvm/pull/471).
- Thirty synchronous Promise combinator variants fail at the host's
  unhandled-rejection checkpoint. Their fixtures intentionally discard the
  rejecting promise and inspect iterator effects synchronously. The
  report cannot establish whether each assertion completed before the
  host exit.
  [Pinned Promise.all exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Promise/all/iter-step-err-no-close.js).
- Test262 requires a callable `$262.IsHTMLDDA` in the Annex B probes.
  The host does not install that object. In the async iterator example, the
  missing value triggers synchronous iterator lookup unexpectedly.
  [Pinned async iterator exemplar](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/annexB/language/statements/for-await-of/iterator-close-return-emulates-undefined-throws-when-called.js).
- Node v26.13.1 coerces the computed key twice in the compound assignment
  probe. Test262 expects a single coercion. The same oracle closes async
  iterators when `next`, `done` or `value` throws in Array.fromAsync.
  ECMA-262 propagates those abrupt completions directly. Pinned Node also
  closes a throwing Object.fromEntries iterator at those steps, while
  ECMA-262 propagates the completion before processing an entry.
  [Compound-assignment case](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/language/expressions/compound-assignment/left-hand-side-property-reference-topropertykey-once-mod.js),
  [ECMA-262 Array.fromAsync](https://tc39.es/ecma262/2026/multipage/indexed-collections.html#sec-array.fromasync),
  [Node Array.fromAsync source](https://raw.githubusercontent.com/nodejs/node/v26.13.1/deps/v8/src/builtins/array-from-async.tq),
  [ECMA-262 AddEntriesFromIterable](https://tc39.es/ecma262/2026/multipage/keyed-collections.html#sec-add-entries-from-iterable).

## Compile blockers by diagnostic

| First reported blocker | Variants |
| --- | ---: |
| the global `Temporal` | 13,378 |
| the global `Atomics` | 782 |
| function declarations inside blocks | 486 |
| with | 341 |
| the global `AsyncDisposableStack` | 252 |
| assignment to an undeclared variable | 200 |
| `await using` declarations | 167 |
| optional chaining | 106 |
| import attributes or phased imports, excluding deferred imports | 35 |
| ambient or decorated classes | 26 |
| the global `Temporal` reached through a shared test helper | 24 |
| `using` declarations in for-of | 17 |
| assignment to an unmodeled `arguments` binding | 12 |
| `using` in switch cases or loop heads | 10 |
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
| Other assertion at first observable difference | 378 |
| Resizable typed-array fixture reads BYTES_PER_ELEMENT from undefined | 344 |
| Missing Annex B HTML String methods | 164 |
| Missing Array.fromAsync | 164 |
| Wrong thrown value or error type | 151 |
| Expected exception absent | 134 |
| Unexpected non-callable or non-constructable value | 81 |
| Unexpected nullish property access or object coercion | 64 |
| Other first observable runtime difference | 60 |
| Missing Array.prototype.copyWithin | 50 |
| Test262 host lacks the callable IsHTMLDDA object | 50 |
| Missing Object.fromEntries | 40 |
| Missing RegExp.escape | 40 |
| Compound assignment key coercion differs between Test262 and Node | 30 |
| Synchronous Promise combinator fixture discards expected rejection | 30 |
| Unexpected unbound identifier | 28 |
| Runner misses thrown Test262Error instances formatted as objects | 26 |
| Missing Object.prototype.__lookupGetter__ | 22 |
| Missing Object.prototype.__lookupSetter__ | 22 |
| Missing Error.isError | 20 |
| Missing Object.prototype.__defineGetter__ | 18 |
| Missing Object.prototype.__defineSetter__ | 18 |
| Other unhandled Promise rejection before test completion | 18 |
| Missing Date.prototype.toTemporalInstant | 16 |
| Front-end panic during code generation | 11 |
| Array mutator writes length on a Boolean primitive | 10 |
| Date daylight-saving offset stress exceeds the execution limit | 8 |
| Other compiler diagnostic | 8 |
| Annex B call-expression assignment target rejected during parsing | 7 |
| Harness async flag handshake | 6 |
| Runtime negative returns the wrong completion | 3 |
| Missing AsyncDisposableStack | 2 |
| Unresolved compile timeout | 2 |
| Unresolved runtime timeout | 2 |
| Module resolution negative reaches execution | 1 |
| Unresolved runtime crash | 1 |

## Features absent in Node v26.13.1

These Test262 cases exercise APIs that are disabled or absent by default in
the pinned differential oracle. The rows still count toward the suite totals.
Node v26.13.1 reports `--no-js-sum-precise` and `--no-js-defer-import-eval`
as defaults. Deferred imports account for 96 of the 131 variants with the
compiler diagnostic `import attributes or phased imports`.

| First reported blocker | Variants |
| --- | ---: |
| Missing immutable ArrayBuffer creation methods | 108 |
| Import defer declarations | 96 |
| Missing Promise.allKeyed | 80 |
| Missing Promise.allSettledKeyed | 76 |
| Missing Iterator.zipKeyed | 76 |
| Missing Iterator.prototype.windows | 64 |
| Missing Iterator.prototype.chunks | 62 |
| Missing Iterator.zip | 60 |
| Missing Iterator.prototype.includes | 54 |
| Missing Iterator.prototype.join | 24 |
| Missing Math.sumPrecise | 18 |

## Excluded ownership areas

| First reported blocker | Variants |
| --- | ---: |
| Intl | 2,872 |
| Async modules | 1,142 |
| Dynamic Function and eval | 496 |
| Dynamic RegExp | 302 |
| Realm host and ShadowRealm | 118 |
| Error.stack | 100 |
| CommonJS | 5 |

The tables account for 17,895 in-scope or unassigned variants, 718 variants
covering features absent in the oracle, and 5,035 identifiable ownership
exclusions.
