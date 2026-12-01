// Read a CLI setting and write a short report to the native stdout stream.
const {argv, env, stdout} = require('node:process');

const mode = argv[2] || env.TSLLVM_CORPUS_REPORT_MODE || 'default';
stdout.write('report mode: ' + mode + '\n');
