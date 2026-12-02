import os, {arch, platform, tmpdir, userInfo, constants, EOL, devNull} from 'node:os';
import bare from 'os';
import {syncBuiltinESMExports} from 'node:module';

console.log(os === bare, arch === os.arch, platform(), arch(), os.endianness());
console.log(os.type(), os.machine(), os.release().length > 0, os.version().length > 0);
console.log(os.hostname().length > 0, os.homedir().length > 0, tmpdir().length > 0);
console.log(String(os.arch) === arch(), String(os.tmpdir) === tmpdir());
console.log(EOL === '\n', devNull, Object.getPrototypeOf(constants) === null);
console.log(constants.errno.ENOENT, constants.signals.SIGTERM, constants.priority.PRIORITY_NORMAL);
console.log(Object.getOwnPropertyDescriptor(constants.errno, 'ENOENT').writable);
console.log(os.totalmem() > 0, os.freemem() > 0, os.uptime() > 0);
console.log(os.availableParallelism() > 0, os.loadavg().length);
const nativeUser = userInfo();
const rawUser = userInfo({encoding: 'buffer'});
console.log(Object.getPrototypeOf(nativeUser) === null, nativeUser.uid === rawUser.uid);
console.log(Buffer.isBuffer(rawUser.username), rawUser.username.toString('utf8') === nativeUser.username);
console.log(nativeUser.homedir === rawUser.homedir.toString('utf8'));
const cpus = os.cpus();
console.log(cpus.length > 0, cpus.every(cpu => typeof cpu.model === 'string' && typeof cpu.times.user === 'number'));
const addresses = Object.values(os.networkInterfaces()).flat();
console.log(addresses.every(entry => entry.family === 'IPv4' || entry.family === 'IPv6'));
console.log(addresses.every(entry => typeof entry.mac === 'string' && typeof entry.internal === 'boolean'));
console.log(typeof os.getPriority());

const old = tmpdir;
os.tmpdir = () => '/new-temp';
console.log(tmpdir === old);
syncBuiltinESMExports();
console.log(tmpdir());
os.tmpdir = old;
syncBuiltinESMExports();
try { os.getPriority('1'); }
catch (error) { console.log(error.name, error.code, error.message); }
try { os.setPriority(20); }
catch (error) { console.log(error.name, error.code, error.message); }
