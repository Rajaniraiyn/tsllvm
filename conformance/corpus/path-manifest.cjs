// Construct portable output filenames from a project layout.
const {posix, win32} = require('node:path');

function outputName(api, root, entry, extension) {
  const source = api.parse(entry);
  return api.relative(root, api.join(source.dir, api.format({name: source.name, ext: extension})));
}

console.log(outputName(posix, '/build', '/build/src/tools/cli.ts', 'js'));
console.log(outputName(win32, 'C:\\build', 'C:\\build\\src\\tools\\cli.ts', 'js'));
