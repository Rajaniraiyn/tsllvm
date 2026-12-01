import {renameSync} from 'node:fs';
import {getPriority} from 'node:os';

try {
  renameSync('./tsllvm-missing-écart', './tsllvm-dest-ño');
} catch (error) {
  console.log(error.name, error.code, error.errno, error.syscall);
  console.log(error.path, error.dest, error.message);
  console.log(Object.keys(error).join(','));
}

try {
  getPriority(2147483647);
} catch (error) {
  console.log(error.name, error.code, error.errno, error.syscall, error.message);
  console.log(error.info.code, error.info.errno, error.info.syscall, error.info.message);
  console.log(Object.keys(error).join(','), Object.keys(error.info).join(','));
}
