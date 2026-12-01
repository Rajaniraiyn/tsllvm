const view = new DataView(new ArrayBuffer(8));

function bits(number) {
  view.setFloat64(0, number);
  return view.getUint32(0).toString(16) + "/" + view.getUint32(4).toString(16);
}

const samples = [
  "-.0", "+.5", "1.e+10", "0012345.6789", "9e+",
  "9007199254740993", "9007199254740995",
  "1.00000000000000011102230246251565404236316680908203125",
  "1.000000000000000111022302462515654042363166809082031251",
  "2.4703282292062327e-324", "2.4703282292062328e-324",
  "-2.4703282292062327e-324", "2.2250738585072011e-308",
  "2.2250738585072012e-308", "1.7976931348623157e308",
  "1.7976931348623159e308", "-0.000e+99999999999999999999999",
  "0." + "0".repeat(1024) + "1e1025",
];

for (let i = 0; i < samples.length; ++i) {
  const sample = samples[i];
  console.log(bits(Number(sample)), bits(parseFloat(sample + "tail")), bits(parseInt(sample, 10)));
}

const parsed = JSON.parse("[-0,2.4703282292062328e-324,1.7976931348623159e308]");
console.log(bits(parsed[0]), bits(parsed[1]), bits(parsed[2]));
