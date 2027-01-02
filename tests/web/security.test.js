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
  assert.ok(paths.includes('http::default_windows_credentials_file(credentials.string(), nvhttp.file_state)'));
  assert.match(config, /if \(shortcut_launch \|\| service_admin_launch\) \{\s*apply_network_security\(vars, nvhttp, stream, sunshine\)/);
  assert.ok(read('src/entry_handler.cpp').includes('http::save_user_creds(config::sunshine.credentials_file'));
});

test('password changes and logins share verification and upgrade before issuing a session', () => {
  const router = read('src/confighttp.cpp');
  const login = router.slice(router.indexOf('void login('), router.indexOf('void logout('));
  const change = router.slice(router.indexOf('void savePassword('), router.indexOf('void savePin('));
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
  assert.ok(router.slice(router.indexOf('void savePassword('), router.indexOf('void savePin(')).includes('login_rate_limiter.reset()'));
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

test('the Web UI keeps privileged paths and command elevation local', () => {
  const policy = read('src/config_security_policy.h');
  const files = read('src_assets/common/assets/web/configs/tabs/Files.vue');
  const config = read('src_assets/common/assets/web/config.html');
  const host = read('src/config.cpp');
  const router = read('src/confighttp.cpp');
  const save = router.slice(router.indexOf('void saveConfig('), router.indexOf('void uploadCover('));
  const check = save.indexOf('config::security::merge_web_config(');
  assert.ok(check >= 0 && check < save.indexOf('file_handler::write_file('));
  assert.ok(save.includes('config::parse_config(contents)'));
  assert.ok(save.includes('!input.is_object()'));
  const inputs = files.match(/<input\b[^>]*>/g);
  assert.equal(inputs.length, 6);
  for (const key of ['log_path', 'file_apps', 'credentials_file', 'file_state', 'pkey', 'cert']) {
    assert.ok(policy.includes('"' + key + '"'));
    const input = inputs.find(tag => tag.includes('id="' + key + '"'));
    assert.match(input, /\breadonly\b/);
    assert.doesNotMatch(input, /v-model/);
  }
  assert.ok(config.includes('tab.id === "files" ||'));
  assert.ok(policy.includes('"allow_elevated_commands"'));
  assert.ok(read('src/config.h').includes('bool allow_elevated_commands;'));
  assert.match(host, /false,\s+\/\/ allow_elevated_commands/);
  assert.ok(host.includes('bool_f(vars, "allow_elevated_commands", sunshine.allow_elevated_commands);'));
  assert.ok(config.includes('"allow_elevated_commands": "disabled"'));
  for (const path of ['docs/configuration.md', 'docs/security-hardening.md', 'docs/examples/soltstlan-lan.conf']) {
    assert.ok(read(path).includes('allow_elevated_commands = disabled'));
  }
  for (const locale of ['en', 'zh']) {
    const {config} = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/' + locale + '.json'));
    assert.ok(config.local_files_note.includes('soltstlan.conf'));
    assert.ok(config.allow_elevated_commands);
  }
});

test('quit requires a JSON request from the authenticated Web UI', () => {
  const router = read('src/confighttp.cpp');
  const quit = router.slice(router.indexOf('void quit('), router.indexOf('void launchApp('));
  const check = quit.indexOf('validateContentType(response, request, "application/json")');
  const auth = quit.indexOf('authenticate(response, request)');
  assert.ok(check >= 0 && check < auth && auth < quit.indexOf('proc::proc.terminate()'));
  const page = read('src_assets/common/assets/web/troubleshooting.html');
  const request = page.slice(page.indexOf('fetch("./api/quit"')).split('.then(')[0];
  assert.ok(request.includes("'Content-Type': 'application/json'"));
});

test('cover uploads enforce the HTTPS host, binary writes and download limits', () => {
  const router = read('src/confighttp.cpp');
  const upload = router.slice(router.indexOf('void uploadCover('), router.indexOf('void getLogs('));
  const check = upload.indexOf('!url.starts_with("https://") || http::url_get_host(url) != "images.igdb.com"');
  assert.ok(check >= 0 && check < upload.indexOf('http::download_file('));
  assert.match(upload, /std::ofstream imgfile\(path, std::ios::binary\)/);
  const http = read('src/httpcommon.cpp');
  assert.ok(http.includes('CURLOPT_PROTOCOLS_STR, "http,https"'));
  assert.ok(http.includes('CURLOPT_CONNECTTIMEOUT, 10L'));
  assert.ok(http.includes('CURLOPT_TIMEOUT, 30L'));
  assert.ok(http.includes('CURLOPT_MAXFILESIZE_LARGE'));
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
  assert.match(host, /true,\s+\/\/ install_steam_drivers/);
  assert.ok(web.includes('"install_steam_audio_drivers": "enabled"'));
  const steam = reference.split('### install_steam_audio_drivers\n')[1].split('</table>')[0];
  assert.match(steam, /<td>Default<\/td>\s*<td colspan="2">@code\{\}\s+enabled\s+@endcode/);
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

test('OTP pairing endpoints and UI are removed and otpauth requests are rejected before queueing', () => {
  const router = read('src/confighttp.cpp');
  const nvhttp = read('src/nvhttp.cpp');
  const header = read('src/nvhttp.h');
  const pinPage = read('src_assets/common/assets/web/pin.html');
  assert.doesNotMatch(router, /\/api\/otp|getOTP/);
  assert.doesNotMatch(header, /request_otp|OTP_EXPIRE_DURATION/);
  assert.doesNotMatch(nvhttp, /request_otp|one_time_pin|otp_passphrase/);
  const pairStart = nvhttp.indexOf('if (it->second == "getservercert"sv)');
  const rejectOtp = nvhttp.indexOf('args.find("otpauth")', pairStart);
  const emplace = nvhttp.indexOf('map_id_sess.emplace(', pairStart);
  assert.ok(pairStart >= 0 && rejectOtp > pairStart && rejectOtp < emplace);
  assert.doesNotMatch(pinPage, /\/api\/otp|requestOTP|qrcode\.min\.js|#OTP/);
});

test('encrypted video batching counts the encryption prefix and avoids Windows VLA buffers', () => {
  const stream = read('src/stream.cpp');
  const winMisc = read('src/platform/windows/misc.cpp');
  assert.ok(stream.includes('video_send_batch_size(blocksize, prefixsize)'));
  assert.ok(stream.includes('video_ratecontrol_packets_per_ms(blocksize, prefixsize)'));
  const sendBatch = winMisc.slice(winMisc.indexOf('bool send_batch('), winMisc.indexOf('bool send(send_info_t'));
  assert.ok(sendBatch.includes('max_uso_bytes = 65507'));
  assert.ok(sendBatch.includes('std::array<WSABUF'));
  assert.doesNotMatch(sendBatch, /WSABUF bufs\[/);
});

test('log rotation refuses symlinks/reparse points and Windows lifecycle checks .1', () => {
  const loggingHeader = read('src/logging.h');
  const loggingSource = read('src/logging.cpp');
  const svc = read('tools/sunshinesvc.cpp');
  const lifecycle = read('tests/security/windows-lifecycle.ps1');
  assert.ok(loggingHeader.includes('symlink_status('));
  assert.ok(loggingHeader.includes('is_windows_reparse_point('));
  assert.ok(loggingSource.includes('is_safe_log_target('));
  assert.ok(svc.includes('RotatePrivateLogFiles'));
  assert.ok(svc.includes('FILE_FLAG_OPEN_REPARSE_POINT'));
  assert.ok(lifecycle.includes('"$log.1"'));
  assert.doesNotMatch(lifecycle, /"\$log\.backup"/);
});

test('new upstream Web UI settings have matching English and Chinese locales', () => {
  const en = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/en.json'));
  const zh = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/zh.json'));
  for (const key of [
    'amd_max_au_size',
    'amd_max_au_size_desc',
    'audio_sink_manual',
    'audio_sink_not_detected',
    'dscp_tagging',
    'dscp_tagging_desc',
    'fp16_sdr_gamma_encoded',
    'fp16_sdr_gamma_encoded_desc',
    'max_stream_resolution',
    'max_stream_resolution_desc',
    'output_name_adapter',
    'output_name_manual',
    'output_name_suggestions',
    'packetsize',
    'packetsize_desc',
  ]) {
    assert.ok(en.config[key], `missing en.json config.${key}`);
    assert.ok(zh.config[key], `missing zh.json config.${key}`);
  }
  const router = read('src/confighttp.cpp');
  for (const fn of ['void getAudioSinks(', 'void getDisplays(']) {
    const start = router.indexOf(fn);
    assert.ok(start >= 0, `missing ${fn}`);
    assert.ok(router.slice(start, start + 240).includes('if (!authenticate(response, request))'));
  }
});

test('DPI scaling and relative mouse sensitivity enforce security boundaries and localized labels', () => {
  const en = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/en.json'));
  const zh = JSON.parse(read('src_assets/common/assets/web/public/assets/locale/zh.json'));
  for (const [section, keys] of [
    ['config', ['dd_dpi_scale', 'dd_dpi_scale_desc', 'mouse_sensitivity', 'mouse_sensitivity_desc']],
    ['pin', ['dpi_scale', 'dpi_scale_desc', 'dpi_scale_follow_global', 'mouse_sensitivity', 'mouse_sensitivity_desc', 'mouse_sensitivity_follow_global']],
  ]) {
    for (const key of keys) {
      assert.ok(en[section][key], `missing en.json ${section}.${key}`);
      assert.ok(zh[section][key], `missing zh.json ${section}.${key}`);
    }
  }
  const winMisc = read('src/platform/windows/misc.cpp');
  const helperStart = winMisc.indexOf('std::error_code run_as_console_user(');
  assert.ok(helperStart >= 0);
  const helper = winMisc.slice(helperStart, helperStart + 1200);
  assert.ok(helper.includes('retrieve_users_token(false)'));
  assert.doesNotMatch(helper, /retrieve_users_token\(true\)/);
  const dpiScale = read('src/platform/windows/dpi_scale.cpp');
  assert.ok(dpiScale.includes('is_windows_reparse_point('));
  assert.ok(dpiScale.includes('symlink_status('));
  assert.ok(dpiScale.includes('run_as_console_user('));
});
