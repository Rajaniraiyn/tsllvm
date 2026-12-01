import {
  Dirent, closeSync, existsSync, fstatSync, lstatSync, mkdirSync, openSync,
  readdirSync, rmdirSync, rmSync, statSync, writeFileSync,
} from 'node:fs';

const root = './tsllvm-fs-dir-' + Date.now() + '-' + Math.random();
try {
  console.log(mkdirSync(root + '/z/sub/', {recursive: true, mode: '755'}) === root);
  console.log(mkdirSync(root + '/z/sub', {recursive: true}));
  mkdirSync(root + '/a');
  writeFileSync(root + '/z/sub/café', 'hello');
  writeFileSync(root + '/b', 'abcdef');
  console.log(readdirSync(root).join(','));
  console.log(readdirSync(root, {recursive: true}).join(','));
  console.log(readdirSync(root, 'buffer').map(name => name.toString('hex')).join(','));
  for (const item of readdirSync(root, {withFileTypes: true, recursive: true})) {
    console.log(item instanceof Dirent, item.name, item.isFile(), item.isDirectory(),
      item.isSymbolicLink(), item.isFIFO(), item.isSocket(),
      item.isBlockDevice(), item.isCharacterDevice(),
      item.parentPath === root || item.parentPath.startsWith(root.slice(2) + '/'));
  }
  const file = statSync(root + '/b');
  const directory = lstatSync(root);
  console.log(file.isFile(), file.size, directory.isDirectory());
  console.log(typeof file.ino, file.atime instanceof Date, file.atime === file.atime);
  console.log(file.mtime.getTime() === Math.round(file.mtimeMs));
  const fd = openSync(root + '/b', 'r');
  try {
    const big = fstatSync(fd, {bigint: true});
    console.log(big.isFile(), big.size.toString(), typeof big.ino, typeof big.ctimeNs);
    console.log(big.ctimeNs / 1000000n === big.ctimeMs);
  } finally {
    closeSync(fd);
  }
  console.log(statSync(root + '/missing', {throwIfNoEntry: false}));
  try {
    rmSync(root);
  } catch (error) {
    console.log(error.code, error.name, error.errno, error.syscall, error.path === root);
  }
  rmdirSync(root + '/a');
  rmSync(root + '/b');
  console.log(existsSync(root + '/b'), readdirSync(root).join(','));
} finally {
  rmSync(root, {recursive: true, force: true});
}
console.log(existsSync(root));
