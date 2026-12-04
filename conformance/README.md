# Conformance baselines

## Test262

`test262-parse.txt` records known parse failures. `test262-exec.txt` records
passing execution variants. See [Building](../docs/building.md#ci-selection) for the
Test262 tasks and CI coverage.

## Real-world corpus

`mise run corpus` builds and runs the programs in
[`scripts/corpus-manifest.ts`](../scripts/corpus-manifest.ts). It writes
`out/corpus.json` and `out/corpus.md`, which compiler CI uploads as
`real-world-corpus`. Each program counts once toward its first explicit
`not supported yet` diagnostic. Compiler errors without that diagnostic, signals,
timeouts, and differences in stdout, stderr or exit status have separate outcomes.
The reporting run expects each Node program to exit successfully.

The manifest records the exact upstream revisions, license files and SHA-256
of every fetched file. Sources are fetched on demand into the gitignored
`.cache/corpus/`, which CI caches by manifest. The runner verifies cached bytes
and stages each program with its dependencies in a temporary directory.
Minimist runs its upstream CLI example and JSON5 runs its upstream CLI on an
upstream test input. The Lodash driver summarizes orders. The Octane drivers
load the upstream harness and call the workloads directly, so the result
reflects their correctness checks without wall-clock scores.

`corpus.txt` lists passing program IDs. CI fails if any listed program stops
passing or if a PR removes an entry. Run `mise run corpus -- --update-baseline`
to record newly passing programs after a full run. Other native outcomes
are reported for prioritization. Oracle failures fail the run.
