# Test262 and real-package blockers

The latest green main CI run at the time of triage was [47102357268](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47102357268#artifacts) at `1755fc24`. The latest complete nightly run was [47031623115](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47031623115#artifacts) at `1b21124c`. Both use Test262 `4e4505c343d64b3c25da2338f2594504b0728594` and the pinned Intl provider. The general CI sample uses eight fixed partitions with mixed optimization levels. The Intl sample overlaps the general sample and is counted separately. The older nightly ran all 32 partitions at `-O2`. Counts across these columns measure different populations.

| Outcome | General main | Intl main | Full nightly |
| --- | ---: | ---: | ---: |
| Pass | 4,577 | 185 | 74,429 |
| Compile unsupported | 1,067 | 1,473 | 17,369 |
| Other compile failure | 1 | 0 | 16 |
| Compile timeout | 0 | 0 | 2 |
| Runtime failure | 171 | 17 | 2,873 |
| Runtime crash | 0 | 0 | 1 |
| Runtime timeout | 0 | 0 | 13 |
| Total | 5,816 | 1,675 | 94,703 |

The [main parse job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47102357268/job/144246832010) passed 103,395 of 103,402 variants. All seven failures are the Annex B call-expression assignment targets in the [parse baseline at the tested commit](https://github.com/Rajaniraiyn/tsllvm/blob/1755fc2427d21d9d990ce4b53973fe3c48fe993c/conformance/test262-parse.txt). That parse run covers a different population from execution. Execution's one other compile failure is a parse error in a staged module dependency (`0++` in `instn-resolve-order-src-reference_FIXTURE.js`). The reports use a combined compile phase for lowering, code generation and linking. The explicit diagnostics below identify lowering or constructor parsing inputs. The main reports show no explicitly identified link failures. A compile timeout without a phase trace remains unassigned within compilation.

## Ranked Test262 causes

Each variant contributes to its first observed cause. Full nightly counts order the rows. The table lists the largest confirmed causes and the smaller candidates for focused changes. A diagnostic count measures how many variants reached that blocker. Later blockers can surface after a fix.

| Phase and cause | General main | Intl main | Full nightly | Tracking |
| --- | ---: | ---: | ---: | --- |
| Lowering reaches missing `Temporal` | 846 | 1,061 | 13,442 | [#746](https://github.com/Rajaniraiyn/tsllvm/issues/746) |
| Lowering rejects observable Intl lookup | 78 | 330 | 1,432 | [#745](https://github.com/Rajaniraiyn/tsllvm/issues/745) |
| Lowering dynamic import has no disk-backed graph | 70 | 0 | 1,135 | [#880](https://github.com/Rajaniraiyn/tsllvm/issues/880) |
| Dynamically assembled Function in the resizable buffer harness creates undefined subclass entries | 19 | 0 | 358 | [#146](https://github.com/Rajaniraiyn/tsllvm/issues/146), [#750](https://github.com/Rajaniraiyn/tsllvm/issues/750) |
| Lowering rejects sloppy `with` | 24 | 0 | 343 | [#885](https://github.com/Rajaniraiyn/tsllvm/issues/885) |
| Test262 Atomics harness reaches missing `$262.agent` host support | 11 | 0 | 224 | [#740](https://github.com/Rajaniraiyn/tsllvm/issues/740) |
| Runtime rejects string code generation with an explicit EvalError | 16 | 0 | 220 | [#146](https://github.com/Rajaniraiyn/tsllvm/issues/146) |
| Lowering rejects reachable `Intl` global | 9 | 41 | 212 | [#745](https://github.com/Rajaniraiyn/tsllvm/issues/745) |
| Constant RegExp constructor rejects unknown modifiers or inverted class ranges at compile time | 14 | 0 | 206 | [#886](https://github.com/Rajaniraiyn/tsllvm/issues/886) |
| Lowering rejects `Intl.DurationFormat` | 6 | 41 | 202 | [#745](https://github.com/Rajaniraiyn/tsllvm/issues/745) |
| Runtime fails within the `Array.fromAsync` tests | 8 | 0 | 168 | [#887](https://github.com/Rajaniraiyn/tsllvm/issues/887) |
| Lowering rejects import attributes or phased imports | 5 | 0 | 131 | [#743](https://github.com/Rajaniraiyn/tsllvm/issues/743) |
| Runtime fails within the `Object.fromEntries` tests | 1 | 0 | 50 | [#889](https://github.com/Rajaniraiyn/tsllvm/issues/889) |
| Runtime misses the Annex B RegExp static descriptors or receiver checks | 5 | 0 | 48 | [#888](https://github.com/Rajaniraiyn/tsllvm/issues/888) |
| Lowering rejects `Error.stack` reads | 4 | 0 | 42 | [#513](https://github.com/Rajaniraiyn/tsllvm/issues/513) |
| Lowering reaches Temporal through a shared property observer | 1 | 0 | 24 | [#883](https://github.com/Rajaniraiyn/tsllvm/issues/883) |

Array.fromAsync has 110 explicit missing-method failures in the full nightly. Object.fromEntries has 22. The remaining failures in those two rows include reflection and exception assertions. Other runtime assertions and unclassified diagnostics remain in the raw reports.

### Reduced cases

- `new RegExp("(?s\u0000:a)")` and `new RegExp("[d-G\\r]")` should throw catchable `SyntaxError` at execution. The constructor's constant-pattern lowering reports unsupported parser reasons instead. Both throws were checked on Node v26.13.1.
- `var x = 0; with ({x: 1}) { console.log(x); }` prints `1` in a sloppy Node script.
- `Object.fromEntries([["x", 1]])` produces `{x: 1}` and `await Array.fromAsync([Promise.resolve(1)])` resolves to `[1]` on Node v26.13.1.
- The [Array.fromAsync property observer case](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/test/built-ins/Array/fromAsync/asyncitems-arraylike-promise.js) only calls `TemporalHelpers.propertyBagObserver`. The 24 nightly variants use that helper in Array.fromAsync (18) or Iterator.from (6). Their Temporal diagnostic is incidental. The four general CI DateTimeFormat cases and 31 dedicated Intl cases that stop at Temporal still need individual fixture review and remain in the main Temporal row.
- The [resizable buffer harness](https://raw.githubusercontent.com/tc39/test262/4e4505c343d64b3c25da2338f2594504b0728594/harness/resizableArrayBufferUtils.js) catches the failure of `new Function('return class My' + type + ' extends ' + type + ' {}')()`. The later read of `ctor.BYTES_PER_ELEMENT` receives an undefined `ctor`. The 358 count matches the runtime symptom traced in the [previous gap analysis](test262-gaps.md).

### Node and specification differences

Pinned Node v26.13.1 lacks Iterator.zip, iterator windows, Promise.allKeyed, immutable ArrayBuffer transfer, Math.sumPrecise and ShadowRealm in its default configuration. Use Test262 for those feature baselines. The [previous gap analysis](test262-gaps.md#shared-causes-worth-tracking) also documents Node's extra computed-key coercion for compound assignment and its iterator-closing differences on abrupt `next`, `done` or `value` in Array.fromAsync and Object.fromEntries. Those assertion results require separate interpretation in differential and Test262 runs.

## Real-package corpus

[The main compatibility report](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47102357268/job/144246832180) compared 30 pinned programs against Node v26.13.1. Twenty-seven matched, with zero oracle failures, runtime mismatches or baseline regressions. Each remaining program contributes once.

| First blocker | Phase | Programs | Tracking |
| --- | --- | ---: | --- |
| Unsupported `node:child_process` import | Compile diagnostic | 1 (`commander-variadic`) | [#881](https://github.com/Rajaniraiyn/tsllvm/issues/881) |
| Unsupported `process.stdin` access | Compile diagnostic | 1 (`json5-cli`) | [#884](https://github.com/Rajaniraiyn/tsllvm/issues/884) |
| Compile exceeded the 30-second budget | Compile timeout, stage unresolved | 1 (`lodash-orders`) | [#882](https://github.com/Rajaniraiyn/tsllvm/issues/882) |

Use `require("node:child_process")` and `process.stdin` as the first two probes. For the timeout, use the pinned Lodash workload and collect phase timings before minimizing it. The [large-package survey](05-survey.md#9-large-real-projects) used a different package set and a ten-minute limit. The Babel and TypeScript results from that survey are historical leads for [#712](https://github.com/Rajaniraiyn/tsllvm/issues/712).

## Reproduce from CI artifacts

Run these commands in the repo. The downloads contain JSON and Markdown reports.

```sh
reports="$HOME/.cache/tsllvm-work/corpus"
gh run download 47102357268 -D "$reports/47102357268" \
  -n real-world-corpus -p 'test262-exec-pr-*'
gh run download 47031623115 -D "$reports/47031623115" \
  -p 'test262-exec-full-*'

for sample in "$reports/47102357268"/test262-exec-pr-[0-7] \
  "$reports/47102357268"/test262-exec-pr-intl \
  "$reports/47031623115"/test262-exec-full-*; do
  jq -c . "$sample"/*.json
done | jq -s '
  group_by(.scope | split(" · ") | first)[] |
  { scope: .[0].scope, partitions: length,
    total: (map(.total) | add),
    passes: (map(.passes[]) | unique | length),
    unsupported: ([.[].unsupportedConstructs[]] | group_by(.construct) |
      map({construct: .[0].construct, count: (map(.variants[]) | unique | length)}) |
      sort_by(-.count)),
    issues: ([.[].issues[]] | group_by([.phase, .category]) |
      map({phase: .[0].phase, category: .[0].category, count: (map(.id) | unique | length)})) }'
jq '{node, totals, regressions, oracleIssues,
     blockers: [.results[] | select(.category != "pass") | {id, phase, category, construct}]}' \
  "$reports/47102357268/real-world-corpus/corpus.json"
```

For the ranked groups, sum diagnostics that share the indicated first cause. Use the variant IDs to split the Temporal observer cases and the runtime fixture families, and use the recorded details to identify `BYTES_PER_ELEMENT`, `getReport`, and explicit EvalError. The reports identify candidate variants. Ratchet only variants verified by the existing Test262 or Node oracle path.
