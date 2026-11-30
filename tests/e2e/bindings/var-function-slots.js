function sloppy() {
  function saved() {}
  var saved = console.log("sloppy initializer");
}

function strict() {
  "use strict";
  function saved() {}
  var { value: saved } = {
    get value() { console.log("strict destructuring initializer"); },
  };
}

sloppy();
strict();
