try {
  require('./a.mjs');
} catch (value) {
  console.log('first failure', value);
}
try {
  require('./b.mjs');
} catch (value) {
  console.log('cycle failure', value);
}
