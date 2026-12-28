import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync, readdirSync} from 'node:fs';
import {createHash, X509Certificate} from 'node:crypto';

const dir = 'src_assets/windows/drivers/sudovda/';
const files = {
  'SudoVDA.inf': 'ad69ac682756f0cf339b081fac7e6e8159fdf2ca01ca69df8945c7246c286925',
  'sudovda.cat': '2f9189de5604bec9d86f51640cc540639e394d9ad0f8e689129375e95f2d22f8',
  'sudovda.cer': '6accdcd519f6179d967db4eaa20ecf25a732ba30e87f4cffebc768b2c13c9007'
};

test('preserve the unapproved Apollo snapshot for provenance only', () => {
  for (const [file, expected] of Object.entries(files)) {
    assert.equal(createHash('sha256').update(readFileSync(dir + file)).digest('hex'), expected);
  }
  const cert = new X509Certificate(readFileSync(dir + 'sudovda.cer'));
  assert.equal(cert.subject, 'CN=sudovda@su.mk');
  assert.equal(cert.issuer, cert.subject);
  assert.deepEqual(readdirSync(dir).sort(), [...Object.keys(files), 'manage-sudovda.ps1'].sort());
});

test('SudoVDA remains optional with no default executable, certificate changes or system cleanup', () => {
  const packaging = readFileSync('cmake/packaging/windows.cmake', 'utf8');
  assert.match(packaging, /set\(CPACK_COMPONENT_SUDOVDA_DISABLED true\)/);
  assert.match(packaging, /install\(FILES "[^"]+\/sudovda\/manage-sudovda.ps1"\s+DESTINATION "scripts"\s+COMPONENT sudovda\)/);
  assert.doesNotMatch(packaging, /install\(DIRECTORY "[^"]*\/drivers/i);
  const manager = readFileSync(dir + 'manage-sudovda.ps1', 'utf8');
  assert.match(manager, /^\$release = \$null$/m);
  assert.doesNotMatch(manager, /certutil|Import-Certificate|Set-ExecutionPolicy|bcdedit|Remove-WindowsDriver|pnputil|nefconc/i);
});
