const source = '{"name":"A long unescaped string that crosses several SIMD blocks","count":42,"ready":true}';
let checksum = 0;
for (let i = 0; i < 20000; i++) {
  const parsed = JSON.parse(source);
  const encoded = JSON.stringify({name: parsed.name, count: parsed.count, ready: parsed.ready});
  checksum += encoded.length + parsed.count;
}
console.log(checksum);
