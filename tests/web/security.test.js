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

test('new Windows credential directories grant access only to SYSTEM and Administrators', () => {
  const script = read('src_assets/windows/misc/service/install-service.bat');
  assert.ok(script.includes(String.raw`set "CREDENTIALS=%ROOT_DIR%\soltstlan-config\credentials"`));
  const acl = script.split(/\r?\n/).filter(line => /^\s*icacls\s/i.test(line));
  assert.equal(acl.length, 1);
  assert.match(acl[0], /^\s*icacls "%CREDENTIALS%" \/inheritance:r \/grant:r "\*S-1-5-18:\(OI\)\(CI\)\(F\)" "\*S-1-5-32-544:\(OI\)\(CI\)\(F\)" \|\|/);
  assert.doesNotMatch(script, /S-1-5-32-545/);
});

test('Windows resolves the administrator file for startup and --creds without requiring shortcut access', () => {
  const config = read('src/config.cpp');
  const paths = config.slice(config.indexOf('path_f(vars, "file_state"'), config.indexOf('path_f(vars, "credentials_file"'));
  assert.match(paths, /#ifdef _WIN32\s+if \(!vars\.contains\("credentials_file"\)\)/);
  assert.ok(paths.includes('platf::appdata() / CA_DIR / "credentials.json"'));
  assert.ok(paths.includes('fs::exists(credentials) || !http::user_creds_exist(nvhttp.file_state)'));
  assert.match(config, /if \(shortcut_launch \|\| service_admin_launch\) \{\s*apply_network_security\(vars, nvhttp, stream, sunshine\)/);
  assert.ok(read('src/entry_handler.cpp').includes('http::save_user_creds(config::sunshine.credentials_file'));
});

test('password changes and logins share verification and upgrade before issuing a session', () => {
  const router = read('src/confighttp.cpp');
  const login = router.slice(router.indexOf('void login('), router.indexOf('void logout('));
  const change = router.slice(router.indexOf('void savePassword('), router.indexOf('void getOTP('));
  for (const handler of [login, change]) {
    const verify = handler.indexOf('http::verify_user_password(');
    const save = handler.indexOf('http::save_user_creds(');
    const reload = handler.indexOf('http::reload_user_creds(');
    assert.ok(verify >= 0 && verify < save && save < reload);
    assert.doesNotMatch(handler, /crypto::hash\(/);
  }
  assert.ok(login.includes('match == http::password_match_e::legacy'));
  assert.ok(login.indexOf('admin_session.start(config::sunshine.salt)') > login.indexOf('http::reload_user_creds('));
});

test('login checks normalized peer backoff before doing password work and reports a retry delay', () => {
  const router = read('src/confighttp.cpp');
  const login = router.slice(router.indexOf('void login('), router.indexOf('void logout('));
  assert.ok(login.includes('net::addr_to_normalized_string(request->remote_endpoint().address())'));
  const check = login.indexOf('login_rate_limiter.retry_after(peer)');
  assert.ok(check >= 0 && check < login.indexOf('http::verify_user_password('));
  assert.ok(login.includes('login_rate_limiter.record_failure(peer)'));
  assert.ok(login.includes('login_rate_limiter.reset()'));
  assert.ok(router.slice(router.indexOf('void savePassword('), router.indexOf('void getOTP(')).includes('login_rate_limiter.reset()'));
  assert.ok(router.includes('client_error_too_many_requests'));
  assert.ok(router.includes('"Retry-After"'));
  const page = read('src_assets/common/assets/web/login.html');
  assert.ok(page.includes('res.status === 429'));
  assert.ok(page.includes("res.headers.get('Retry-After')"));
  for (const locale of ['en', 'zh']) {
    const {welcome} = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/' + locale + '.json'));
    assert.ok(welcome.login_retry_after.includes('{count}'));
    assert.ok(welcome.login_rate_limited);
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
