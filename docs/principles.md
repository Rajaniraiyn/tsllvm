# Engineering principles

These apply to every feature, built-in and optimization. When a design decision comes up, prefer the option that generalizes, so that one mechanism covers many behaviors.

## 1. Functionally equivalent, natively different

tsllvm must be observably identical to Node.js and ECMA-262, but under the hood nothing has to resemble a JS engine.

- Built-ins are native: compiler intrinsics with semantic knowledge, plus runtime C compiled to bitcode and inlined. No JS shims.
- Language features lower to whatever is fastest while preserving observable behavior:
  - async/await and Promise chains become coroutines or state machines with an exactly ordered microtask queue.
  - Iterators and generators that don't escape become inlined loops.
  - Objects that don't escape become scalars.
  - `try`/`finally` becomes explicit control flow.
- A "real" JS object is materialized only when something can observe it.

## 2. Built-ins are real, replaceable values, optimized under guards

Real programs patch built-ins. Ink and many logging, testing and APM libraries save `console.log`, install a wrapper, and call the saved native function from it. Polyfills replace `Promise` and `Array.prototype` methods. That has to keep working everywhere, so there is one mechanism for all built-ins, not a special case per built-in:

- **One intrinsic registry.** Every built-in (`console.*`, `Math.*`, `JSON.*`, `String.prototype.*`, `Promise`, Node modules) is described once:
  - its native implementation
  - its semantic facts for the compiler: purity, folding, effects, and specializations by argument representation
  - how to materialize it as an ordinary JS function or object when it's observed
- **A watchpoint per assumption.** A fast path such as "`console.log` is still the original", "`Array.prototype[Symbol.iterator]` is unmodified" or "`globalThis.Math` is untouched" depends on a watchpoint cell. Any write that could change the assumption flips the cell. That includes a property write, `delete`, `defineProperty`, a prototype change, or the object escaping to code we can't see.
  - Each optimized site checks the cell, which is hoistable and nearly free.
  - If the cell is flipped, the site takes the compiled generic path.
- **Closed-world proof removes the guard.** When whole-program analysis proves nothing writes the slot, the check disappears and the call becomes the direct, folded native code. In `console.log("hello")`, that's one write of constant bytes.
- **Saving and wrapping keep working.** `const orig = console.log` gets the native function value. Calling `orig(...)` from a wrapper is the same direct native call, plus a check that `orig` is still the intrinsic.

## 3. One mechanism, many behaviors

Look for the state machine or abstraction underneath a family of features, and build it once:

- **Watchpoints** guard every speculation: built-ins, shapes and prototypes, TS type hints and profile-guided assumptions.
- **Compiled generic paths** are the only fallback for every failed guard. There's never an interpreter.
- **Completions**: normal, throw, return, break and continue. One representation covers exceptions, `finally`, generators, async functions and iterator closing.
- **Suspendable frames**: one coroutine and state-machine transform covers generators, async functions, async generators and `for await`.
- **Hidden classes, inline caches and representation tags** apply uniformly to user objects, built-in objects, module namespaces and arguments objects.

## 4. Practical compatibility first, test262 as the measuring stick

No engine is 100% conformant, and no product needs that. Priorities:

1. Don't silently diverge. Anything unsupported is a compile error that names the construct.
2. Behavior that real programs rely on: npm packages, CLIs, servers, Ink-style terminal apps, test frameworks. A corpus of real programs and packages, difftested against Node, sits next to test262.
3. test262 is the ratchet: the pass list only grows, and the blocker-frequency report decides what to build next.

## 5. Hot paths hyper-optimized, everything else correct

Optimizations come from proof first (closed-world analysis, types, ranges, escape analysis) and from guarded speculation second (watchpoints, shapes, hints, profiles). Generic compiled code is the safety net. Every optimization:

- has an off-switch
- has a test that runs with it on, off and deliberately wrong
- is measured with `mise run bench`
