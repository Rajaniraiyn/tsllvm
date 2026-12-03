try {
  new RegExp("\uD800(", "ig");
} catch (error) {
  console.log(error.name, error.message === "Invalid regular expression: /\uD800(/gi: Unterminated group");
}
try {
  RegExp("x", "\uDFFF");
} catch (error) {
  console.log(error.name, error.message === "Invalid flags supplied to RegExp constructor '\uDFFF'");
}

function rejected(pattern, flags) {
  try {
    new RegExp(pattern, flags);
  } catch (error) {
    console.log(error.name, error.message);
  }
}
rejected("(?:a", "");
rejected("(?=a", "");
rejected(")", "");
rejected("\\", "");
rejected("\\a\\", "u");
rejected("\\1", "u");
rejected("\\k<missing>", "u");
rejected("(?ii:a)", "");
rejected("(?i-i:a)", "");
rejected("(?-:a)", "");
rejected("[^\\q{ab}]", "v");

try {
  new RegExp("(?i-i:a)");
} catch (error) {
  console.log(error.name, error.message);
}

try {
  new RegExp("(?s\u0000:a)");
} catch (error) {
  console.log(error.name, error.message === "Invalid regular expression: /(?s\u0000:a)/: Invalid group");
}
try {
  new RegExp("[d-G\\r]");
} catch (error) {
  console.log(error.name, error.message === "Invalid regular expression: /[d-G\\r]/: Range out of order in character class");
}
