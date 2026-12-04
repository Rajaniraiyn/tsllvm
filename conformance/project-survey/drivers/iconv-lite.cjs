const iconv = require("iconv-lite");
const text = "Grüße, 東京! ¥€";
for (const enc of ["utf8", "latin1", "win1252", "utf16le", "shift_jis", "gbk", "koi8-r"]) {
  const buf = iconv.encode(text, enc);
  console.log(enc, buf.length, buf.toString("hex").slice(0, 32), iconv.decode(buf, enc));
}
console.log(iconv.encodingExists("cp1251"), iconv.decode(Buffer.from([0xcf, 0xf0, 0xe8, 0xe2, 0xe5, 0xf2]), "cp1251"));
