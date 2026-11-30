const commonjs = require('node:console');
const original = commonjs.log;
const replacement = (value) => original('late:', value);
commonjs.log = replacement;
import('node:console').then((namespace) => {
  original(namespace.default === commonjs, namespace.log === replacement);
  console.log('module exposed');
  namespace.log('named export');
  commonjs.log = original;
});
