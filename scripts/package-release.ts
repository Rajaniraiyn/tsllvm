// Smoke-test the staged compiler away from the build and package it for distribution.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createReadStream } from 'node:fs';
import { copyFile, mkdir, mkdtemp, rm, writeFile } from 'node:fs/promises';
import { arch, platform, tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

const architecture = { x64: 'x86_64', arm64: 'aarch64' }[arch()];
const system = platform();
if (!architecture || (system !== 'linux' && system !== 'darwin')) {
  throw new Error(`Unsupported release host ${arch()}-${system}`);
}

const scratch = await mkdtemp(join(tmpdir(), 'tsllvm-release-'));
try {
  const label = `tsllvm-${architecture}-${system}`;
  const staging = join(scratch, label);
  await mkdir(staging);
  const binary = join(staging, 'tsllvm');
  await copyFile('target/release/tsllvm', binary);
  await copyFile('LICENSE', join(staging, 'LICENSE'));

  const env = { ...process.env };
  delete env.LD_LIBRARY_PATH;
  delete env.DYLD_LIBRARY_PATH;
  const inspect = (file: string) =>
    system === 'linux'
      ? execFileSync('ldd', [file], { env, encoding: 'utf8' })
      : execFileSync('otool', ['-L', file], { env, encoding: 'utf8' });
  const assertStandalone = (file: string) => {
    const libraries = inspect(file);
    if (/lib(?:LLVM|MLIR)|not found/i.test(libraries)) {
      throw new Error(`Unexpected shared dependencies in ${file}:\n${libraries}`);
    }
  };
  assertStandalone(binary);

  const source = join(scratch, 'smoke.js');
  await writeFile(source, 'console.log(41 + 1);\n');
  const oracle = execFileSync(process.execPath, [source]);
  const native = execFileSync(binary, ['run', '--runtime-link=bitcode', source], {
    cwd: scratch, env,
  });
  if (!native.equals(oracle)) throw new Error('Release smoke output differs from Node');

  if (system === 'linux') {
    // Computed RegExp in generated programs can opt into a companion.
    const companion = join(scratch, 'tsllvm-regexp', 'libtsllvm.so');
    await mkdir(join(scratch, 'tsllvm-regexp'));
    await copyFile('target/release/libtsllvm.so', companion);
    assertStandalone(companion);
    const regex = join(scratch, 'regexp.js');
    await writeFile(regex, 'console.log(new RegExp(["a", "b"].join("")).test("abc"));\n');
    await copyFile(companion, join(staging, 'libtsllvm.so'));
    const result = execFileSync(binary, ['run', regex], { cwd: scratch, env });
    if (!result.equals(execFileSync(process.execPath, [regex]))) {
      throw new Error('Release RegExp companion output differs from Node');
    }
    await rm(join(staging, 'libtsllvm.so'));
  }

  const output = resolve('out/release');
  await mkdir(output, { recursive: true });
  const pack = async (name: string, directory: string) => {
    const archive = join(output, name);
    execFileSync('tar', ['-czf', archive, '-C', scratch, directory]);
    const hash = createHash('sha256');
    for await (const chunk of createReadStream(archive)) hash.update(chunk);
    await writeFile(`${archive}.sha256`, `${hash.digest('hex')}  ${name}\n`);
  };
  await pack(`${label}.tar.gz`, label);
  if (system === 'linux') await pack(`${label}-regexp.tar.gz`, 'tsllvm-regexp');
} finally {
  await rm(scratch, { recursive: true, force: true });
}
