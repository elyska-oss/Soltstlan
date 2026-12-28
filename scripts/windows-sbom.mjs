// Extend npm's CycloneDX graph with the Windows build inputs and staged binaries.
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [stage, packages, artifacts] = process.argv.slice(2);
const read = path => readFileSync(path, 'utf8');
const git = (...args) => execFileSync('git', args, { encoding: 'utf8' }).trim();
function sha256(path) {
  const bytes = readFileSync(path);
  if (!bytes.length) throw new Error('Empty build input ' + path);
  return createHash('sha256').update(bytes).digest('hex');
}
const bom = JSON.parse(read(0));
if (bom.bomFormat !== 'CycloneDX' || !bom.components.length || !stage || !packages) {
  throw new Error('Expected npm CycloneDX input, a staging directory and a pacman inventory');
}
const revision = git('rev-parse', 'HEAD');
const ui = bom.metadata.component;
ui.name = 'soltstlan';
bom.components.push(ui);
bom.metadata.component = {
  type: 'application', name: 'Soltstlan', version: revision, 'bom-ref': 'Soltstlan',
  externalReferences: [{ type: 'vcs', url: 'https://github.com/elyska-oss/Soltstlan' }],
};
bom.metadata.lifecycles = [{ phase: 'build' }];
const root = { ref: 'Soltstlan', dependsOn: [ui['bom-ref']] };
bom.dependencies.push(root);

function include(ref, component) {
  bom.components.push({ 'bom-ref': ref, type: 'library', ...component });
  root.dependsOn.push(ref);
}

const gamepadInstaller = 'scripts/vigembus_installer.exe';
const withGamepad = existsSync(join(stage, gamepadInstaller));

// Read committed source URLs rather than possibly credential-bearing remotes.
const modules = git('submodule', 'foreach', '--quiet', '--recursive', `
  printf '%s\\t%s\\t%s\\t%s\\n' "$displaypath" "$sha1" "$(git rev-parse HEAD)" "$(git config -f "$toplevel/.gitmodules" --get "submodule.$name.url")"
`);
for (const line of modules.split(/\r?\n/)) {
  const [name, version, actual, url] = line.split('\t');
  if (name === 'third-party/ViGEmClient' && !withGamepad) continue;
  if (version !== actual) throw new Error('Submodule revision mismatch for ' + name);
  if (!url?.startsWith('https://')) throw new Error('Missing submodule origin for ' + name);
  include('git:' + name, { name, version, externalReferences: [{ type: 'vcs', url }] });
}

for (const line of read(packages).trim().split(/\r?\n/)) {
  const [name, version] = line.split(/\s+/);
  if (!name.startsWith('mingw-w64-ucrt-x86_64-')) continue;
  if (!version) throw new Error('Missing MSYS2 package version for ' + name);
  include('msys2:' + name, { name, version, scope: 'optional',
    externalReferences: [{ type: 'distribution', url: 'https://packages.msys2.org/package/' + name }] });
}
if (!root.dependsOn.includes('msys2:mingw-w64-ucrt-x86_64-gcc')) throw new Error('Missing UCRT64 inventory');

const [, boost] = read('cmake/dependencies/Boost_Sunshine.cmake').match(/set\(BOOST_VERSION "([^"]+)"/);
include('Boost', { name: 'Boost', version: boost, externalReferences: [{ type: 'vcs', url: 'https://github.com/boostorg/boost' }] });
for (const line of read('scripts/windows-libraries.sha256').trim().split(/\r?\n/)) {
  const [content, name] = line.split('  ');
  if (sha256(name) !== content) throw new Error('Library mismatch for ' + name);
  include('archive:' + name, { name, hashes: [{ alg: 'SHA-256', content }] });
}
// CPack strips PE files in its component tree before NSIS reads them.
// Preserve the build input digest separately from the shipped file digest.
function addPayload(nsisRoot) {
  const payload = {
    'soltstlan.exe': 'application',
    'tools/soltstlansvc.exe': 'application',
    'tools/dxgi-info.exe': 'dxgi',
    'tools/audio-info.exe': 'audio',
    'zlib1.dll': 'application',
  };
  if (nsisRoot && existsSync(join(nsisRoot, 'gamepad')) !== withGamepad) {
    throw new Error('Staged and packaged gamepad components differ');
  }
  if (withGamepad) {
    if (!root.dependsOn.includes('git:third-party/ViGEmClient')) throw new Error('Missing ViGEmClient inventory');
    payload[gamepadInstaller] = 'gamepad';
  }
  const display = 'tools/soltstlan-vda.exe';
  const pins = new Map();
  if (existsSync(join(stage, display)) || nsisRoot?.endsWith('-vda-test-Windows-x64')) {
    if (nsisRoot && !nsisRoot.endsWith('-vda-test-Windows-x64')) throw new Error('Unexpected test driver in release');
    payload[display] = 'application';
    const manifest = 'scripts/virtual-display/package.sha256';
    for (const file of ['manage.ps1', 'package.sha256', 'TEST-DRIVER.txt']) {
      const name = 'virtual-display/' + file;
      pins.set(name, sha256('scripts/' + name));
      payload[name] = file === 'TEST-DRIVER.txt' ? 'virtualdisplay' : 'application';
    }
    for (const line of read(manifest).trim().split(/\r?\n/)) {
      const [, hash, path] = line.match(/^([a-f0-9]{64})  ((?:driver|notices)\/[a-zA-Z0-9_.-]+)$/);
      pins.set('virtual-display/' + path, hash);
      payload['virtual-display/' + path] = 'application';
    }
    include('SoltstlanVDA', { name: 'SoltstlanVDA (private test)', version: '0.1.0.2',
      externalReferences: [{ type: 'vcs', url: 'https://github.com/SudoMaker/SudoVDA/tree/a4b09fa2aa731a964d0cb5d139cb1e6240e4da12' }] });
  }
  for (const [name, component] of Object.entries(payload)) {
    const staged = sha256(join(stage, name));
    const content = nsisRoot ? sha256(join(nsisRoot, component, name)) : staged;
    if (pins.has(name) && (pins.get(name) !== content || staged !== content)) {
      throw new Error('Private display package mismatch for ' + name);
    }
    const file = { type: 'file', name, hashes: [{ alg: 'SHA-256', content }] };
    if (staged !== content) {
      file.properties = [{ name: 'soltstlan:build:stage-sha256', value: staged }];
    }
    if (component === 'gamepad') {
      const [, url, pin] = read('cmake/packaging/windows.cmake').match(/"(https:\/\/github.com\/nefarius\/ViGEmBus\/[^"]+)"[\s\S]*?EXPECTED_HASH SHA256=([a-f0-9]{64})/);
      if (staged !== pin || content !== pin) throw new Error('ViGEmBus digest mismatch');
      file.externalReferences = [{ type: 'distribution', url }];
    }
    include((nsisRoot ? 'nsis:' : 'stage:') + name, file);
  }
}
const serialize = () => JSON.stringify(bom, null, 2) + '\n';
if (artifacts) {
  // Match the artifact upload glob, then validate the CPack version syntax.
  const installers = readdirSync(artifacts, { withFileTypes: true }).filter(entry =>
    entry.name.startsWith('Soltstlan-') && entry.name.endsWith('-Windows-x64.exe'));
  if (installers.length !== 1 || !installers[0].isFile()) throw new Error('Expected exactly one Soltstlan x64 installer');
  const installer = installers[0].name;
  const version = installer.match(/^Soltstlan-(\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?)-Windows-x64\.exe$/);
  if (!version) throw new Error('Unexpected CPack version in ' + installer);
  bom.metadata.component.version = version[1];
  bom.metadata.component.properties = [{ name: 'soltstlan:source:commit', value: revision }];
  if (process.env.SOLTSTLAN_SOURCE_OVERLAY_SHA256) {
    const value = process.env.SOLTSTLAN_SOURCE_OVERLAY_SHA256;
    if (!/^[a-f0-9]{64}$/.test(value)) throw new Error('Invalid source overlay digest');
    bom.metadata.component.properties.push({ name: 'soltstlan:source:overlay-sha256', value });
  }
  const hash = sha256(join(artifacts, installer));
  const nsis = join(artifacts, '_CPack_Packages', 'win64', 'NSIS');
  if (sha256(join(nsis, installer)) !== hash) throw new Error('Installer differs from NSIS output');
  addPayload(join(nsis, installer.slice(0, -4)));
  bom.metadata.component.hashes = [{ alg: 'SHA-256', content: hash }];
  const inventory = 'Soltstlan.cdx.json';
  writeFileSync(join(artifacts, inventory), serialize());
  const inventoryHash = sha256(join(artifacts, inventory));
  writeFileSync(join(artifacts, 'SHA256SUMS'), `${hash} *${installer}\n${inventoryHash} *${inventory}\n`);
} else {
  addPayload();
  process.stdout.write(serialize());
}
