import path, {basename, dirname, extname, join, normalize, parse, resolve} from 'node:path';
import posix from 'path/posix';
import win32 from 'node:path/win32';
import {syncBuiltinESMExports} from 'node:module';

console.log(path === posix, path.posix === path, win32 === path.win32, win32.posix === posix);
console.log(posix.sep, posix.delimiter, win32.sep, win32.delimiter);
console.log(posix._makeLong === posix.toNamespacedPath, win32._makeLong === win32.toNamespacedPath);
const original = normalize;
path.normalize = value => 'wrapped:' + value;
console.log(normalize === original);
syncBuiltinESMExports();
console.log(normalize('one/..'));
path.normalize = original;
syncBuiltinESMExports();

for (const value of ['', '/', '///', '//root', '///root', '/..', './a/../b/', '../a//b//', '.x', '..x', 'file.', 'dir//café.tar.gz/']) {
  console.log(JSON.stringify([normalize(value), dirname(value), basename(value), extname(value), parse(value)]));
}
console.log(basename('file.txt', '.txt'), basename('foo', 'foo'), basename('/foo/', 'foo'));
console.log(join('', '/a', '../', 'b/'), resolve('discarded', '/a', 'b/..', 'file'));
console.log(posix.isAbsolute('/a'), posix.isAbsolute('a'), posix.relative('/a/b/c', '/a/d/e'));
console.log(posix.format({root: '/', name: 'x', ext: 'txt'}), posix.format({dir: 'x', base: 'y.z'}));
console.log(posix.toNamespacedPath(null) === null);

for (const value of ['C:', 'C:/', 'C:relative', 'C:../part', 'C:/a//b/../', 'C:\\x\\.config', '\\\\host\\share\\dir\\..', '\\\\host\\share', '\\\\?\\C:\\x\\f.txt', '//a/b', './C:child']) {
  console.log(JSON.stringify([win32.normalize(value), win32.dirname(value), win32.basename(value), win32.extname(value), win32.parse(value)]));
}
console.log(win32.join('//host', 'share', 'a/../b'), win32.resolve('c:/old', 'C:next'));
console.log(win32.isAbsolute('C:next'), win32.isAbsolute('C:/next'), win32.relative('C:/a/b', 'c:/A/c'));
console.log(win32.relative('C:/a', 'D:/b'), win32.toNamespacedPath('D:/user/files'));
console.log(win32.toNamespacedPath('\\\\host\\share\\folder'));
console.log(win32.format({root: 'C:\\', name: 'item', ext: '.json'}));

for (const run of [() => posix.basename(1, 2), () => posix.join(1), () => win32.resolve(1), () => posix.relative(true, ''), () => win32.format([])]) {
  try { run(); }
  catch (error) { console.log(error.code, error.message); }
}
