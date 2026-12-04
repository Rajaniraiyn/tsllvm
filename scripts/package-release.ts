// Smoke-test the staged compiler away from the build and package it for distribution.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { createReadStream } from 'node:fs';
import { copyFile, cp, mkdir, mkdtemp, rm, utimes, writeFile } from 'node:fs/promises';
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
  await copyFile('third_party/ryu/LICENSE-Boost', join(staging, 'LICENSE-Ryu'));
  await copyFile('third_party/simdutf/LICENSE-MIT', join(staging, 'LICENSE-simdutf'));
  await copyFile('third_party/fast_float/LICENSE-MIT', join(staging, 'LICENSE-fast_float'));
  await copyFile('third_party/temporal/LICENSE-MIT', join(staging, 'LICENSE-Temporal-MIT'));
  await copyFile('third_party/temporal/LICENSE-Apache', join(staging, 'LICENSE-Temporal-Apache'));
  await copyFile('runtime/LICENSE.v8', join(staging, 'LICENSE-V8'));
  await copyFile('crates/tsllvm-regexp/src/UNICODE-LICENSE.txt', join(staging, 'LICENSE-Unicode'));
  const withIntl = system === 'linux' && architecture === 'x86_64';
  if (withIntl) {
    await cp('target/release/intl-provider', join(staging, 'intl-provider'), { recursive: true });
  }

  const env = { ...process.env };
  delete env.LD_LIBRARY_PATH;
  delete env.DYLD_LIBRARY_PATH;
  delete env.TSLLVM_REGEXP_ARCHIVE;
  delete env.TSLLVM_INTL_PROVIDER;
  env.XDG_CACHE_HOME = join(scratch, 'cache');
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
    const regex = join(scratch, 'regexp.js');
    await writeFile(regex, 'console.log(new RegExp(["a", "b"].join("")).test("abc"));\n');
    const result = execFileSync(binary, ['run', '--static', regex], { cwd: scratch, env });
    if (!result.equals(execFileSync(process.execPath, [regex]))) {
      throw new Error('Embedded RegExp archive smoke output differs from Node');
    }
  } else {
    const platformSmoke = join(scratch, 'platform.mjs');
    const sample = join(scratch, 'stat-sample');
    await copyFile('tests/e2e/node/platform/main.mjs', platformSmoke);
    await writeFile(sample, 'stat sample\n');
    await utimes(sample, 1_600_000_000.125, 1_600_000_001.25);
    const expected = execFileSync(process.execPath, [platformSmoke, sample]);
    const actual = execFileSync(binary, ['run', '--runtime-link=bitcode', platformSmoke, sample], {
      cwd: scratch, env,
    });
    if (!actual.equals(expected)) {
      throw new Error(`macOS platform smoke output differs from Node\nNode:\n${expected}\nNative:\n${actual}`);
    }
  }

  const output = resolve('out/release');
  await mkdir(output, { recursive: true });
  const name = `${label}.tar.gz`;
  const archive = join(scratch, name);
  execFileSync('tar', ['-czf', archive, '-C', scratch, label]);
  if (withIntl) {
    const extracted = join(scratch, 'extracted');
    await mkdir(extracted);
    execFileSync('tar', ['-xzf', archive, '-C', extracted]);
    const executable = join(extracted, label, 'tsllvm');
    for (const fixture of ['release-package-date.js', 'release-package.js']) {
      const source = join(scratch, fixture);
      await copyFile(join('tests/e2e/intl/with-provider', fixture), source);
      const expected = execFileSync(process.execPath, [source], { env });
      const actual = execFileSync(executable, ['run', '--runtime-link=bitcode', source], {
        cwd: scratch, env,
      });
      if (!actual.equals(expected)) {
        throw new Error(`${fixture} output differs from Node\nNode:\n${expected}\nNative:\n${actual}`);
      }
      console.log(`${fixture} matched Node (${actual.length} stdout bytes)`);
    }
  }
  const hash = createHash('sha256');
  for await (const chunk of createReadStream(archive)) hash.update(chunk);
  await copyFile(archive, join(output, name));
  await writeFile(join(output, `${name}.sha256`), `${hash.digest('hex')}  ${name}\n`);
} finally {
  await rm(scratch, { recursive: true, force: true });
}
