// Save a small CLI result and read it back through the ordinary filesystem API.
const fs = require('node:fs');
const path = 'tsllvm-corpus-' + Date.now() + '-' + Math.random();
try {
  fs.writeFileSync(path, JSON.stringify({ title: 'Résumé', count: 33 }));
  const original = JSON.parse(fs.readFileSync(path, 'utf8'));
  console.log(original.title, original.count);
} finally {
  if (fs.existsSync(path)) fs.unlinkSync(path);
}
