import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import test from 'node:test';

test('Web UI dependencies are pinned and integrity checked', () => {
  const manifest = JSON.parse(readFileSync('package.json'));
  const lock = JSON.parse(readFileSync('package-lock.json'));
  assert.equal(lock.lockfileVersion, 3);
  for (const group of ['dependencies', 'devDependencies']) {
    assert.deepEqual(lock.packages[''][group], manifest[group]);
    for (const [name, version] of Object.entries(manifest[group])) {
      assert.equal(lock.packages['node_modules/' + name].version, version);
    }
  }
  for (const [name, pkg] of Object.entries(lock.packages)) {
    if (!name) continue;
    assert.match(pkg.resolved, /^https:\/\/registry\.npmjs\.org\//, name);
    assert.match(pkg.integrity, /^sha512-[A-Za-z0-9+/]{86}==$/, name);
  }
  assert.match(readFileSync('.npmrc', 'utf8'), /^ignore-scripts=true$/m);
});

test('ViGEmBus uses the same SHA-256 pin during build and installation', () => {
  const cmake = readFileSync('cmake/packaging/windows.cmake', 'utf8');
  const installer = readFileSync('src_assets/windows/misc/gamepad/install-gamepad.ps1', 'utf8');
  const [, digest] = cmake.match(/EXPECTED_HASH SHA256=([a-f0-9]{64})/);
  assert.ok(installer.includes(`$expected = '${digest}'`));
  assert.match(installer, /Get-FileHash .* -Algorithm SHA256[\s\S]*throw [\s\S]*Start-Process/);
});

test('inherited CUDA download pins agree with both Flatpak architectures', () => {
  const cuda = JSON.parse(readFileSync('packaging/linux/flatpak/modules/cuda.json'));
  const sources = cuda.sources.filter(source => source.url?.endsWith('.run'));
  assert.equal(sources.length, 2);
  for (const file of ['scripts/linux_build.sh', 'docker/clion-toolchain.dockerfile', 'packaging/linux/fedora/Sunshine.spec']) {
    const script = readFileSync(file, 'utf8');
    for (const {sha256} of sources) {
      assert.ok(script.includes('cuda_hash=' + sha256), file);
    }
    assert.match(script, /sha256sum --check --strict -\s+chmod a\+x/);
  }
});

test('Windows release records cover staged binaries, build inputs and exactly one installer', t => {
  const cwd = mkdtempSync(join(tmpdir(), 'Soltstlan build '));
  t.after(() => rmSync(cwd, { recursive: true, force: true }));
  const write = (file, contents) => {
    mkdirSync(dirname(join(cwd, file)), { recursive: true });
    writeFileSync(join(cwd, file), contents);
  };
  const digest = data => createHash('sha256').update(data).digest('hex');
  // A local gitlink exercises the real revision and source discovery without cloning.
  const env = Object.fromEntries(Object.entries(process.env).filter(([key]) => !key.startsWith('GIT_')));
  env.GIT_CONFIG_NOSYSTEM = '1';
  env.GIT_CONFIG_GLOBAL = join(cwd, 'empty.gitconfig');
  const git = (...args) => execFileSync('git', ['-c', 'user.name=Fixture', '-c', 'user.email=test@example.invalid', ...args],
    { cwd, env, encoding: 'utf8' }).trim();
  git('init', '-q');
  const mod = 'third-party/build-deps';
  git('init', '-q', mod);
  git('-C', mod, 'commit', '-qm', 'fixture', '--allow-empty');
  const pin = git('-C', mod, 'rev-parse', 'HEAD');
  write('.gitmodules', `[submodule "deps"]\n path = ${mod}\n url = https://example.invalid/deps\n`);
  const gamepadModule = 'third-party/ViGEmClient';
  git('init', '-q', gamepadModule);
  git('-C', gamepadModule, 'commit', '-qm', 'gamepad fixture', '--allow-empty');
  const gamepadPin = git('-C', gamepadModule, 'rev-parse', 'HEAD');
  write('.gitmodules', readFileSync(join(cwd, '.gitmodules'), 'utf8') +
    `[submodule "gamepad"]\n path = ${gamepadModule}\n url = https://example.invalid/gamepad\n`);
  git('update-index', '--add', '--cacheinfo', `160000,${gamepadPin},${gamepadModule}`);
  git('add', '.gitmodules');
  git('update-index', '--add', '--cacheinfo', `160000,${pin},${mod}`);
  git('commit', '-qm', 'fixture');

  const archive = mod + '/dist/Windows-AMD64/lib/libavcodec.a';
  write(archive, 'codec');
  write('scripts/windows-libraries.sha256', `${digest('codec')}  ${archive}\r\n`);
  write('msys2-packages.txt', 'bash 5.2\r\nmingw-w64-ucrt-x86_64-gcc 14.1-1\r\n');
  write('cmake/dependencies/Boost_Sunshine.cmake', readFileSync('cmake/dependencies/Boost_Sunshine.cmake'));
  const stage = 'cmake-build-windows/stage';
  const files = ['soltstlan.exe', 'tools/soltstlansvc.exe', 'tools/dxgi-info.exe', 'tools/audio-info.exe',
    'zlib1.dll', 'scripts/vigembus_installer.exe'];
  for (const file of files) write(join(stage, file), file);
  const driver = files.at(-1);
  write('cmake/packaging/windows.cmake', readFileSync('cmake/packaging/windows.cmake', 'utf8')
    .replace(/EXPECTED_HASH SHA256=[a-f0-9]{64}/, 'EXPECTED_HASH SHA256=' + digest(driver)));
  const output = 'cmake-build-windows/cpack_artifacts';
  const installer = 'Soltstlan-0.1.0-dev-Windows-x64.exe';
  write(join(output, installer), 'mock installer');
  const nsis = join(output, '_CPack_Packages', 'win64', 'NSIS');
  write(join(nsis, installer), 'mock installer');
  const payload = join(nsis, installer.slice(0, -4));
  const groups = ['application', 'application', 'dxgi', 'audio', 'application', 'gamepad'];
  const packed = file => file === driver ? file : 'stripped ' + file;
  files.forEach((file, i) => write(join(payload, groups[i], file), packed(file)));
  const input = JSON.stringify({
    bomFormat: 'CycloneDX', specVersion: '1.5',
    metadata: { component: { 'bom-ref': 'ui', type: 'library', name: 'ui' } },
    components: [{ 'bom-ref': 'vue', type: 'library', name: 'vue' }],
    dependencies: [{ ref: 'ui', dependsOn: ['vue'] }],
  });
  const run = () => spawnSync(process.execPath, [resolve('scripts/windows-sbom.mjs'), stage, 'msys2-packages.txt', output],
    { cwd, env, input, encoding: 'utf8' });
  const result = run();
  assert.equal(result.status, 0, result.stderr);
  const read = file => readFileSync(join(cwd, output, file), 'utf8');
  const bom = JSON.parse(read('Soltstlan.cdx.json'));
  assert.equal(bom.metadata.component.version, '0.1.0-dev');
  assert.equal(bom.metadata.component.properties[0].value, git('rev-parse', 'HEAD'));
  assert.equal(bom.metadata.component.hashes[0].content, digest('mock installer'));
  const components = new Map(bom.components.map(c => [c['bom-ref'], c]));
  assert.equal(components.size, bom.components.length);
  assert.equal(components.get('git:' + mod).version, pin);
  assert.equal(components.get('git:' + gamepadModule).version, gamepadPin);
  assert.equal(components.get('msys2:mingw-w64-ucrt-x86_64-gcc').version, '14.1-1');
  assert.equal(components.get('archive:' + archive).hashes[0].content, digest('codec'));
  for (const file of files) {
    const record = components.get('nsis:' + file);
    assert.equal(record.hashes[0].content, digest(packed(file)));
    if (file !== driver) assert.equal(record.properties[0].value, digest(file));
  }
  for (const dep of bom.dependencies) {
    for (const ref of dep.dependsOn) assert.ok(components.has(ref), ref);
  }
  const checksums = [installer, 'Soltstlan.cdx.json'].map(file => `${digest(read(file))} *${file}\n`).join('');
  assert.equal(read('SHA256SUMS'), checksums);
  write(join(nsis, installer), 'stale installer');
  assert.match(run().stderr, /Installer differs/);
  write(join(nsis, installer), 'mock installer');
  write(join(payload, 'gamepad', driver), 'modified');
  assert.match(run().stderr, /ViGEmBus digest mismatch/);
  write(join(payload, 'gamepad', driver), driver);
  write(join(stage, driver), 'modified');
  assert.match(run().stderr, /ViGEmBus digest mismatch/);
  write(join(stage, driver), driver);
  // An initialized but unused ViGEm checkout is not a standard build input.
  rmSync(join(cwd, stage, driver));
  assert.match(run().stderr, /gamepad components differ/);
  rmSync(join(cwd, payload, 'gamepad'), { recursive: true });
  const standard = run();
  assert.equal(standard.status, 0, standard.stderr);
  assert.doesNotMatch(read('Soltstlan.cdx.json'), /ViGEm/i);
  write(join(stage, driver), driver);
  write(join(payload, 'gamepad', driver), driver);
  // A private installer must account for every driver byte, including the
  // catalog signature and notices, in both the staging and NSIS trees.
  const privateOutput = 'private-output';
  const privateName = 'Soltstlan-0.1.0-dev-vda-test-Windows-x64.exe';
  const privateNsis = join(privateOutput, '_CPack_Packages', 'win64', 'NSIS');
  const privatePayload = join(privateNsis, privateName.slice(0, -4));
  write(join(privateOutput, privateName), 'private installer');
  write(join(privateNsis, privateName), 'private installer');
  files.forEach((file, i) => write(join(privatePayload, groups[i], file), packed(file)));
  const kit = readFileSync('scripts/virtual-display/package.sha256', 'utf8').trim().split('\n')
    .map(line => line.split('  ')[1]);
  const inputs = new Map(kit.map(file => ['virtual-display/' + file, file]));
  inputs.set('virtual-display/package.sha256', kit.map(file => digest(file) + '  ' + file).join('\n'));
  inputs.set('virtual-display/manage.ps1', 'test manager');
  inputs.set('virtual-display/TEST-DRIVER.txt', 'notice');
  for (const [name, contents] of inputs) {
    if (!name.split('/')[2]) write(join('scripts', name), contents);
    write(join(stage, name), contents);
    write(join(privatePayload, name.endsWith('TEST-DRIVER.txt') ? 'virtualdisplay' : 'application', name), contents);
  }
  const helper = 'tools/soltstlan-vda.exe';
  write(join(stage, helper), 'native helper');
  write(join(privatePayload, 'application', helper), 'stripped helper');
  assert.match(run().stderr, /Unexpected test driver in release/);
  const privateRun = () => spawnSync(process.execPath,
    [resolve('scripts/windows-sbom.mjs'), stage, 'msys2-packages.txt', privateOutput],
    { cwd, env: { ...env, SOLTSTLAN_SOURCE_OVERLAY_SHA256: digest('overlay') }, input, encoding: 'utf8' });
  const checked = privateRun();
  assert.equal(checked.status, 0, checked.stderr);
  const privateBom = JSON.parse(readFileSync(join(cwd, privateOutput, 'Soltstlan.cdx.json')));
  assert.equal(privateBom.metadata.component.properties[1].value, digest('overlay'));
  for (const [name, content] of [...inputs, [helper, 'stripped helper']]) {
    assert.equal(privateBom.components.find(c => c['bom-ref'] === 'nsis:' + name).hashes[0].content, digest(content));
  }
  write(join(privatePayload, 'application/virtual-display/driver/soltstlanvda.cat'), 'changed');
  assert.match(privateRun().stderr, /Private display package mismatch/);
  write(join(output, installer), '');
  assert.match(run().stderr, /Empty build input/);
  write(join(output, 'Soltstlan-0.2.0-Windows-x64.exe'), 'second build');
  assert.match(run().stderr, /Expected exactly one/);
  write(archive, 'modified');
  assert.match(run().stderr, /Library mismatch/);
});
