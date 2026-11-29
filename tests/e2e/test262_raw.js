#!/usr/bin/env node
/*---
flags: [raw]
negative:
  phase: runtime
  type: ReferenceError
---*/
"use strict";

console.log("before the uncaught error");
test262MissingBinding;
