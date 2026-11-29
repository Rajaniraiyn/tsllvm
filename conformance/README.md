# Conformance baselines

Each file lists the test IDs (`<path under test262/test>:<variant>`) that are currently expected to fail. They work as a ratchet:

- CI fails when a test fails that isn't listed here (a regression).
- CI also fails when a listed test now passes. Remove it from the list so it can't silently regress again.

To regenerate a list, run `python3 tools/test262/run.py --mode parse --update-baseline`. CI uploads the freshly computed failures as an artifact on every run, so you don't have to run it locally.

## Real-world corpus

`mise run corpus` builds and runs the programs in
[`scripts/corpus-manifest.ts`](../scripts/corpus-manifest.ts). It writes
`out/corpus.json` and `out/corpus.md`, which compiler CI uploads as
`real-world-corpus`. Each program counts once toward its first explicit
`not supported yet` diagnostic. Compiler errors without that diagnostic, signals,
timeouts, and differences in stdout, stderr or exit status have separate outcomes.
The reporting run expects each Node program to exit successfully.

The manifest records the exact upstream revisions, license files and SHA-256
of every fetched file. Use `mise run corpus:fetch` to populate or repair the
gitignored `.cache/corpus/` ahead of a run. The runner verifies cached bytes
and stages each program with its dependencies in a temporary directory.
Minimist runs its upstream CLI example and JSON5 runs its upstream CLI on an
upstream test input. The Lodash driver summarizes orders. The Octane drivers
load the upstream harness and call the workloads directly, so the result
reflects their correctness checks without wall-clock scores.

`corpus.txt` lists passing program IDs. CI fails if any listed program stops
passing or if a PR removes an entry. Run `mise run corpus -- --update-baseline`
to record newly passing programs after a full run. Other native outcomes
are reported for prioritization. Oracle failures fail the run.
