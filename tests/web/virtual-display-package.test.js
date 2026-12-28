import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';

const read = name => readFileSync(name, 'utf8');
const manifest = read('scripts/virtual-display/package.sha256');
const approved = new Map(manifest.trimEnd().split('\n').map(entry => {
  const [digest, name] = entry.split('  ');
  assert.match(digest, /^[a-f0-9]{64}$/);
  return [name, digest];
}));
const packaging = read('cmake/packaging/virtual_display.cmake');
const nsis = read('cmake/packaging/soltstlan.nsh');
const manager = read('scripts/virtual-display/manage.ps1');

test('private display kit pins are consistent across setup, native ownership and catalog checks', () => {
  assert.deepEqual([...approved.keys()].sort(), [
    'driver/SoltstlanVDA-test.cer', 'driver/SoltstlanVDA.dll', 'driver/SoltstlanVDA.inf',
    'driver/soltstlanvda.cat', 'notices/MS-PL.txt', 'notices/SudoMaker-README.md',
  ]);
  const pin = approved.get('driver/SoltstlanVDA-test.cer');
  const hash = createHash('sha256').update(manifest).digest('hex');
  for (const text of [manager, packaging]) assert.ok(text.includes(hash));
  for (const text of [manager, nsis, read('scripts/virtual-display/TEST-DRIVER.txt'),
    read('tests/security/windows-display-lifecycle.ps1')]) assert.ok(text.includes(pin));
  assert.ok(read('tools/virtual_display_state.h').includes(approved.get('driver/SoltstlanVDA.inf')));
  assert.doesNotMatch(packaging, /install\(DIRECTORY|file\((GLOB|DOWNLOAD)/i);
  assert.match(packaging, /CPACK_COMPONENT_VIRTUALDISPLAY_DISABLED true/);
  assert.match(read('cmake/packaging/windows.cmake'), /set\(SOLTSTLAN_VDA_PACKAGE "" CACHE PATH/);
});

test('retained selections and unattended defaults never authorize private trust', () => {
  assert.match(nsis, /StrCpy \$vda_approved 0\s+\$\{If\} \$\{Silent\}/);
  assert.match(nsis, /"\/ACCEPTVDA=" \$1[\s\S]+?\$1 != "\$\{VDA_PIN\}"\s+SetErrorLevel 87\s+Abort/);
  assert.match(nsis, /\$\{IfNot\} \$\{Silent\}\s+\$\{AndIf\} \$\{SectionIsSelected\} \$\{virtualdisplay\}\s+MessageBox MB_YESNO\|MB_DEFBUTTON2/);
  assert.match(nsis, /"\/REMOVEVDA=" \$1[\s\S]+?\$1 == "\$\{VDA_PIN\}"/);
  assert.equal((nsis.match(/\$\{If\} \$vda_approved == 1\s+!insertmacro SoltstlanDisplayCommand/g) ?? []).length, 2);
  assert.doesNotMatch(manager, /Set-ExecutionPolicy|bcdedit|pnputil|certutil|Invoke-WebRequest/i);
});

test('private driver approval and enabling virtual desktops are independent', () => {
  assert.match(nsis, /StrCpy \$vda_headless ""/);
  assert.match(nsis, /"\/HEADLESS=" \$1[\s\S]+?\$1 != "1"\s+\$\{OrIf\} \$vda_approved != 1\s+SetErrorLevel 87/);
  assert.match(nsis, /\$vda_approved == 1\s+MessageBox MB_YESNO\|MB_DEFBUTTON2[^\n]+IDNO \+2\s+StrCpy \$vda_headless "-EnableForNewConfig"/);
  assert.match(nsis, /SoltstlanDisplayCommand "-Action Install -AcceptCertificateSHA256 \$\{VDA_PIN\} \$vda_headless"/);
});
