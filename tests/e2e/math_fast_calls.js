// Direct calls are eligible for folding without a realm object.
console.log(Math.sin(1), Math.exp(1), Math.log1p(0.5), Math.round(-0.5));
console.log(Math.sqrt(Math.abs(-16)), Math.imul(0xffffffff, 5));

function numeric(x) {
  // The same lowering must preserve ToNumber for non-number inputs.
  console.log(Math.abs(x), Math.floor(x), Math.ceil(x), Math.trunc(x), Math.sqrt(x), Math.sin(x));
}
numeric("2.5");
numeric(-0);
numeric(-0.25);
numeric(true);
numeric(undefined);
