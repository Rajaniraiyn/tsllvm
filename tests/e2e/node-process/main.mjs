// difftest: compare-stderr
import proc, {arch, argv, env, exitCode, hrtime, nextTick, stderr, stdout} from 'node:process';
import {syncBuiltinESMExports} from 'node:module';
import {resolve} from 'node:path';

console.log(proc === process, argv === process.argv, env === process.env);
console.log(argv[0] === process.execPath, argv[1].endsWith('main.mjs'), argv.slice(2).length);
console.log(typeof process.argv0, process.pid > 0, arch, process.platform);
console.log(stdout.fd, stderr.fd, stdout.writableHighWaterMark);

const key = 'TSLLVM_PROCESS_ENV_ORACLE_FIXTURE';
env[key] = 'first';
console.log(env[key], key in env, Object.keys(env).includes(key));
const descriptor = Object.getOwnPropertyDescriptor(env, key);
console.log(descriptor.value, descriptor.writable, descriptor.enumerable, descriptor.configurable);
Object.defineProperty(env, key, {value: 'second', writable: true, enumerable: true, configurable: true});
console.log(process.env[key]);
delete env[key];
console.log(key in env);

const originalCwd = proc.cwd;
proc.cwd = () => '/virtual-root';
console.log(resolve('sub'));
proc.cwd = originalCwd;

const now = hrtime();
const elapsed = hrtime(now);
console.log(now.length, now[1] >= 0, now[1] < 1000000000);
console.log(elapsed[0] >= 0, typeof hrtime.bigint());
for (const run of [() => hrtime(1), () => hrtime([1])]) {
  try { run(); }
  catch (error) { console.log(error.code, error.message); }
}

const before = exitCode;
proc.exitCode = 4;
console.log(before === exitCode, proc.exitCode);
syncBuiltinESMExports();
console.log(exitCode);
for (const code of ['0x10', 2147483649, null]) {
  proc.exitCode = code;
  console.log('exitCode', proc.exitCode);
}
for (const code of ['', 'bad', 1.5, NaN, 9007199254740992, 1n]) {
  try { proc.exitCode = code; }
  catch (error) { console.log(error.code, error.message); }
}
proc.exitCode = 0;
syncBuiltinESMExports();

stdout.write('stdout\n', error => console.log('write callback', error));
stdout.write(new Uint8Array([0x62, 0x79, 0x74, 0x65, 0x0a]));
stderr.write('stderr\n');
nextTick(() => console.log('next tick'));
console.log('end of entry');
