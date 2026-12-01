const values = [];
for (let i = 0; i < 24; i++) {
  values[i] = i;
}
delete values[3];
values[26] = 26;
console.log(values[0], 3 in values, values[23], 24 in values, values[26]);

values[35] = -0;
for (let i = 36; i < 160; i++) {
  values[i] = i + 0.25;
}
console.log(values[1], 3 in values, 34 in values, 1 / values[35], values[159]);

values[150] = "widen";
values[361] = false;
console.log(values.length, values[150], values[159], values[361], 160 in values);

values[10000] = true;
console.log(values.length, values[10000], values[150], 3 in values);

const holes = [];
for (let i = 0; i < 192; i++) {
  holes[i] = i;
}
delete holes[62];
console.log(holes[61], 62 in holes, holes[63], holes[64], holes[191]);

holes.length = 65;
holes[193] = undefined;
console.log(62 in holes, holes[63], holes[64], 65 in holes, 191 in holes, 193 in holes);

holes.length = 64;
holes[129] = 129;
console.log(holes[63], 64 in holes, 128 in holes, holes[129]);

holes.length = 0;
holes[130] = 130;
console.log(0 in holes, 63 in holes, 129 in holes, holes[130]);

holes[131] = 131;
holes.length = 131;
holes[135] = 135;
console.log(holes[130], 131 in holes, 134 in holes, holes[135]);
