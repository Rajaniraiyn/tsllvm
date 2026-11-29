# Conformance baselines

Each file lists the test IDs (`<path under test262/test>:<variant>`) that are currently expected to fail. They work as a ratchet:

- CI fails when a test fails that isn't listed here (a regression).
- CI also fails when a listed test now passes. Remove it from the list so it can't silently regress again.

To regenerate a list, run `python3 tools/test262/run.py --mode parse --update-baseline`. CI uploads the freshly computed failures as an artifact on every run, so you don't have to run it locally.
