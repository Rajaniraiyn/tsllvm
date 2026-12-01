// Save a small CLI result and read it back through the ordinary filesystem API.
const fs = require('node:fs');
const path = 'tsllvm-corpus-' + Date.now() + '-' + Math.random();
try {
  const fd = fs.openSync(path, 'w+');
  try {
    const body = JSON.stringify({ title: 'Résumé', count: 33 });
    fs.writeSync(fd, body);
    const header = Buffer.alloc(2);
    fs.readSync(fd, header, { position: 0 });
    console.log(header.toString());
  } finally {
    fs.closeSync(fd);
  }
  const original = JSON.parse(fs.readFileSync(path, 'utf8'));
  console.log(original.title, original.count);
} finally {
  if (fs.existsSync(path)) fs.unlinkSync(path);
}
