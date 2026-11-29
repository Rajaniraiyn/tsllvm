function route(mode) {
  let saved = 3;
  try {
    try {
      if (mode === 0) return saved;
      if (mode === 1) throw "original";
      return 5;
    } finally {
      saved = 4;
      console.log("inner finally", saved);
      if (mode === 1) return 6;
      if (mode === 2) throw "replacement";
    }
  } catch (value) {
    console.log("caught", value);
    return 7;
  } finally {
    console.log("outer finally");
    if (mode === 3) return 8;
  }
}
console.log(route(0), route(1), route(2), route(3), route(4));

outer: for (let i = 0; i < 5; i++) {
  try {
    try {
      if (i === 0) continue outer;
      if (i === 1) break outer;
      if (i === 2) throw "overridden";
      if (i === 3) break outer;
      console.log("loop body", i);
    } finally {
      console.log("loop inner", i);
      if (i === 1) continue outer;
      if (i === 2) continue outer;
      if (i === 3) break outer;
    }
  } finally {
    console.log("loop outer", i);
  }
}
inside: {
  try {
    local: while (true) {
      break local;
    }
    console.log("still in try");
    break inside;
  } finally {
    console.log("labeled finally");
  }
}
console.log("done");

function returnVsJump() {
  for (let i = 0; i < 2; i++) {
    try {
      return 0;
    } finally {
      if (i === 0) continue;
      break;
    }
  }
  return 9;
}
console.log(returnVsJump());
