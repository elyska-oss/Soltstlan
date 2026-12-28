import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const read = path => readFileSync(path, 'utf8');

test('SCM create and upgrade store a quoted Soltstlan executable', () => {
  const script = read('src_assets/windows/misc/service/install-service.bat');
  assert.ok(script.includes(String.raw`set "SERVICE_BIN=%ROOT_DIR%\tools\soltstlansvc.exe"`));
  const commands = script.split(/\r?\n/).filter(line => /binPath=/i.test(line));
  assert.equal(commands.length, 2);
  for (const verb of ['create', 'config']) {
    assert.ok(commands.some(line => line.trim().startsWith(
      String.raw`sc ${verb} %SERVICE_NAME% binPath= "\"%SERVICE_BIN%\"" `)));
  }
});

test('certificate callback never waives an unknown issuer', () => {
  assert.doesNotMatch(read('src/crypto.cpp'), /case\s+X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY/);
});

test('new installations agree across host, UI and configuration reference', () => {
  const host = read('src/config.cpp');
  const web = read('src_assets/common/assets/web/config.html');
  const reference = read('docs/configuration.md');
  const example = read('docs/examples/soltstlan-lan.conf').split(/\r?\n/);
  assert.match(host, /"pc",\s+\/\/ origin web manager/);
  assert.match(host, /0,\s+\/\/ flags/);
  assert.match(host, /false,\s+\/\/ install_steam_drivers/);
  assert.ok(web.includes('"install_steam_audio_drivers": "disabled"'));
  const steam = reference.split('### install_steam_audio_drivers\n')[1].split('</table>')[0];
  assert.match(steam, /<td>Default<\/td>\s*<td colspan="2">@code\{\}\s+disabled\s+@endcode/);
  const router = read('src/confighttp.cpp');
  assert.ok(router.includes('net::web_ui_bind_address(http::origin_web_ui_allowed, address_family)'));
  const restriction = router.indexOf('restrict_origins(server, http::origin_web_ui_allowed');
  assert.ok(restriction > router.lastIndexOf('server.resource['));
  assert.ok(restriction > router.lastIndexOf('server.default_resource['));
  assert.ok(restriction < router.indexOf('server->start('));
  for (const [key, value] of Object.entries({
    origin_web_ui_allowed: 'pc', lan_encryption_mode: 2, wan_encryption_mode: 2, upnp: 'disabled'
  })) {
    if (value === 2) assert.ok(host.includes('ENCRYPTION_MODE_MANDATORY,  // ' + key));
    assert.ok(web.includes('"' + key + '": ' + JSON.stringify(value)));
    const section = reference.split('### ' + key + '\n')[1].split('</table>')[0];
    assert.ok(section.includes('            ' + value + '\n'));
    assert.ok(section.includes(key + ' = ' + value));
    assert.ok(example.includes(key + ' = ' + value));
  }
});
