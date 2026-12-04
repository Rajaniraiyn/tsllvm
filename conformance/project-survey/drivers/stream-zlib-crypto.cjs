const { pipeline, Readable, Transform, Writable } = require("node:stream");
const zlib = require("node:zlib");
const crypto = require("node:crypto");
const records = Array.from({ length: 200 }, (_, i) => `record ${i} ${"x".repeat(i % 50)}\n`);
const plain = crypto.createHash("sha256");
const parts = [];
const upper = new Transform({
  transform(chunk, _encoding, done) {
    const text = chunk.toString().toUpperCase();
    plain.update(text);
    done(null, text);
  },
});
const sink = new Writable({ write(chunk, _encoding, done) { parts.push(chunk); done(); } });
pipeline(Readable.from(records), upper, zlib.createGzip({ level: 6 }), sink, (error) => {
  if (error) throw error;
  const gz = Buffer.concat(parts);
  const back = zlib.gunzipSync(gz).toString();
  console.log("gzip bytes", gz.length, "roundtrip", back.length, back.slice(0, 12));
  console.log("sha256", plain.digest("hex"));
  console.log("hmac", crypto.createHmac("sha1", "key").update("message").digest("base64"));
  console.log("deflateRaw", zlib.deflateRawSync(Buffer.from("aaaaaaaaaabbbbbbbbbb")).toString("hex"));
  console.log("random", crypto.randomBytes(16).length, crypto.randomUUID().length);
});
