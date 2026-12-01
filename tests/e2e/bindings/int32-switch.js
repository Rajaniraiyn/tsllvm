function classify(value) {
  let label = '';
  switch (value) {
    case -2147483648: return 'min';
    case -3: return 'negative';
    case -0: label = 'first:';
    case 0: return label + 'zero';
    default: label = 'default:';
    case 7: return label + 'seven';
    case 2147483647: return 'max';
  }
}

const object = {
  valueOf() {
    console.log('unexpected coercion');
    return 7;
  },
};
for (const value of [-2147483648, -3, -0, 0, 7, 2147483647,
                     2147483648, 4294967303, 7.5, Infinity, NaN,
                     '7', 7n, object, undefined, null]) {
  console.log(classify(value));
}

function caseValue() {
  console.log('evaluated case');
  return 11;
}

switch (11) {
  case 0: break;
  case 1: break;
  case caseValue(): console.log('computed'); break;
  case 2: break;
  case 3: break;
}
