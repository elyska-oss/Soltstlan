// Run after the Vite build. Each page uses a fresh browser context, a synthetic
// origin and intercepted requests. No server, credentials or hardware required.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { resolve, sep } from 'node:path';
import { after, before, test } from 'node:test';
import { chromium } from 'playwright-core';

const web = resolve(process.env.SOLTSTLAN_TEST_WEB_DIR || 'build/assets/web');
const origin = 'https://soltstlan.invalid';
const device = {
  name: 'Fixture', uuid: 'fixture-1', perm: 0x03000000, display_mode: '',
  allow_client_commands: false, always_use_virtual_display: false, enable_legacy_ordering: true,
  dpi_scale: -1, mouse_sensitivity: 0
};
let browser;
before(async () => {
  browser = await chromium.launch(process.platform === 'win32' ? { channel: 'msedge' } : {});
});
after(async () => browser?.close());

async function open(t, path, locale = 'en', config = {}, init) {
  const page = await browser.newPage({ serviceWorkers: 'block' });
  if (init) await page.addInitScript(init);
  page.setDefaultTimeout(8000);
  const messages = JSON.parse(readFileSync(resolve(web, 'assets/locale', locale + '.json')));
  const errors = [];
  const dialogs = [];
  const posts = [];
  const pending = { request_id: 'fixture-request', address: '192.0.2.11' };
  const video = { status: true, driver: 'SoltstlanVDA', driverStatus: 0, probeEncoder: 'quicksync' };
  const desktop = { width: 2560, height: 1440, millihertz: 59940 };
  const signal = { width: 3840, height: 2160, millihertz: 60000 };
  const display = {
    status: true, phase: 'off', enabled: false, locked: false, hdr: false,
    tvId: '', plugId: '', hotkey: '', hotkeyActive: false, issue: '', capture: '', requested: {},
    devices: [
      { id: 'tv-12345678', name: 'Same model', connector: 'HDMI', display: 'DISPLAY1',
        primary: true, active: true, hdr: true, mode: desktop, signal, modes: [desktop, signal] },
      { id: 'plug-87654321', name: 'Same model', connector: 'DP', display: '',
        primary: false, active: false, hdr: null, mode: {}, modes: [desktop] }
    ]
  };
  const commands = [];
  const windowsGamepad = config.windowsGamepad ?? false;
  let approve = false;
  page.on('pageerror', error => errors.push(error.message));
  page.on('dialog', async dialog => {
    dialogs.push([dialog.type(), dialog.message()]);
    if (approve) await dialog.accept();
    else await dialog.dismiss();
  });
  t.after(async () => {
    await page.close();
    assert.deepEqual(errors, []);
  });
  await page.route('**/*', async route => {
    const request = route.request();
    const url = new URL(request.url());
    if (url.origin === origin) {
      if (request.method() === 'POST' && url.pathname === '/api/physical-display') {
        if (request.headers()['content-type'] !== 'application/json') errors.push('Missing JSON content type');
        posts.push({ path: url.pathname, body: request.postDataJSON() });
        const next = commands.shift();
        if (next?.status === false) return route.fulfill({ json: next });
        return route.fulfill({ json: Object.assign(display, next) });
      }
      if (request.method() === 'POST' && ['/api/config', '/api/pin', '/api/clients/update'].includes(url.pathname)) {
        posts.push({ path: url.pathname, body: request.postDataJSON() });
        return route.fulfill({ json: { status: true } });
      }
      const data = {
        '/api/configLocale': { locale },
        '/api/config': { status: true, platform: 'windows', windowsGamepad, ...config },
        '/api/audio-sinks': { status: true, sinks: { '{audio-id-1}': 'Steam Streaming Speakers', '{audio-id-2}': 'Sony Audio' } },
        '/api/displays': { status: true, displays: { '{display-id-1}': 'XG27JCG (\\\\.\\DISPLAY1)', '{display-id-2}': 'Dummy Plug (\\\\.\\DISPLAY2)' } },
        '/api/video-status': video,
        '/api/physical-display': display,
        '/api/apps': { apps: [], current_app: '', host_name: '', host_uuid: '' },
        '/api/logs': '',
        '/api/clients/list': { status: true, platform: 'windows', windowsGamepad, named_certs: [device] },
        '/api/pin': pending
      };
      if (Object.hasOwn(data, url.pathname)) return route.fulfill({ json: data[url.pathname] });
      const pathname = url.pathname === '/login' ? '/login.html' : url.pathname;
      const file = resolve(web, '.' + pathname);
      if (file.startsWith(web + sep) && /^\/(assets\/|images\/|index\.html$|config\.html$|pin\.html$|apps\.html$|login\.html$|troubleshooting\.html$)/.test(pathname)) {
        return route.fulfill({ path: file });
      }
    }
    errors.push('Unexpected request ' + url.pathname);
    return route.abort();
  });
  await page.goto(origin + path);
  await page.locator('#app:not([v-cloak])').waitFor();
  return { page, messages, dialogs, posts, pending, video, display, commands, confirm: () => { approve = true; } };
}

test('confirmed quit sends a JSON request to the host', async t => {
  const { page, messages, confirm } = await open(t, '/troubleshooting.html');
  const url = origin + '/api/quit';
  await page.route(url, route => route.abort());
  const posted = page.waitForRequest(url);
  confirm();
  await page.getByRole('button', { name: messages.troubleshooting.quit_apollo, exact: true }).click();
  const request = await posted;
  assert.equal(request.method(), 'POST');
  assert.equal(request.headers()['content-type'], 'application/json');
  assert.deepEqual(request.postDataJSON(), {});
});

test('login removes only legacy credentials and never saves credentials on submit', async t => {
  const { page } = await open(t, '/login?redir=./config.html#network', 'en', {}, () => {
    if (location.pathname !== '/login') return;
    localStorage.setItem('soltstlan.login', JSON.stringify({ username: 'old', password: 'old' }));
    localStorage.setItem('soltstlan.theme', 'dark');
    localStorage.setItem('other.login', 'unrelated');
    // Record even transient writes before the next page runs its own cleanup.
    const save = Storage.prototype.setItem;
    Storage.prototype.setItem = function (key, value) {
      if (String(value).includes('fixture-password')) save.call(sessionStorage, 'credential-write', 'yes');
      return save.call(this, key, value);
    };
  });
  assert.equal(await page.locator('input[type=checkbox]').count(), 0);
  assert.equal(await page.locator('#usernameInput').inputValue(), '');
  assert.equal(await page.locator('#passwordInput').inputValue(), '');
  assert.equal(await page.locator('#passwordInput').getAttribute('autocomplete'), 'current-password');
  assert.deepEqual(await page.evaluate(() => ({ ...localStorage })), { 'soltstlan.theme': 'dark', 'other.login': 'unrelated' });
  const requests = [];
  await page.route(origin + '/api/login', route => {
    requests.push(route.request().postDataJSON());
    return route.fulfill({ status: requests.length === 1 ? 401 : 200, body: '' });
  });
  await page.fill('#usernameInput', 'fixture');
  await page.fill('#passwordInput', 'fixture-password');
  await page.locator('button[type=submit]').click();
  await page.locator('.alert-danger').waitFor();
  assert.equal(await page.evaluate(() => localStorage.getItem('soltstlan.login')), null);
  await page.locator('button[type=submit]').click();
  await page.waitForURL(origin + '/config.html#network');
  assert.equal(requests.length, 2);
  assert.deepEqual(requests[1], { username: 'fixture', password: 'fixture-password' });
  assert.equal(await page.evaluate(() => sessionStorage.getItem('credential-write')), null);
});

test('login renders even if browser storage is unavailable', async t => {
  const { page } = await open(t, '/login', 'en', {}, () => {
    Object.defineProperty(window, 'localStorage', { get() { throw new DOMException('Denied', 'SecurityError'); } });
  });
  assert.equal(await page.locator('#passwordInput').isEditable(), true);
});

for (const locale of ['en', 'zh']) {
  test('login explains server backoff with or without a retry time in ' + locale, async t => {
    const { page, messages } = await open(t, '/login', locale);
    let retryAfter = '30';
    await page.route(origin + '/api/login', route => route.fulfill({
      status: 429,
      headers: retryAfter ? { 'Retry-After': retryAfter } : {},
      json: { status: false }
    }));
    await page.fill('#usernameInput', 'fixture');
    await page.fill('#passwordInput', 'fixture-password');
    const submit = page.locator('button[type=submit]');
    const error = page.getByRole('alert');
    await submit.click();
    await error.waitFor();
    assert.match(await error.innerText(), locale === 'en' ? /30 seconds/ : /30 秒/);
    retryAfter = '';
    await submit.click();
    await error.filter({ hasText: messages.welcome.login_rate_limited }).waitFor();
    assert.equal(await submit.isEnabled(), true);
  });
}

test('upgraded sessions clean up immediately and logout only navigates on success or expiry', async t => {
  const { page, dialogs, messages } = await open(t, '/config.html', 'zh', {}, () => {
    if (location.pathname === '/config.html') localStorage.setItem('soltstlan.login', 'invalid JSON');
  });
  assert.equal(await page.evaluate(() => localStorage.getItem('soltstlan.login')), null);
  const logout = page.getByRole('button', { name: messages.navbar.logout, exact: true });
  const requests = [];
  await page.route(origin + '/api/logout', route => {
    const request = route.request();
    requests.push([request.method(), request.headers()['content-type'], request.postDataJSON()]);
    return route.fulfill({ status: requests.length === 1 ? 500 : 204 });
  });
  const failed = page.waitForEvent('dialog');
  await logout.click();
  await failed;
  assert.deepEqual(dialogs, [['alert', messages.navbar.logout_failed]]);
  assert.equal(page.url(), origin + '/config.html');
  await logout.click();
  await page.waitForURL(origin + '/login');
  assert.deepEqual(requests, Array(2).fill(['POST', 'application/json', {}]));
  await page.goto(origin + '/config.html');
  await page.route(origin + '/api/logout', route => route.fulfill({ status: 401 }));
  await page.setViewportSize({ width: 390, height: 844 });
  await page.locator('.navbar-toggler').click();
  await logout.click();
  await page.waitForURL(origin + '/login');
});

test('video status distinguishes live capture from probes and clears stale details after authentication failure', async t => {
  const { page, messages, video } = await open(t, '/index.html', 'zh');
  const card = page.locator('#video-status');
  const strings = messages.video_status;
  await card.getByText(strings.idle).waitFor();
  assert.ok((await card.innerText()).includes(strings.probe_encoder));
  assert.equal(await card.getByText(strings.capture_gpu).count(), 0);
  Object.assign(video, { captureGpu: 'Intel VF', captureDisplay: 'DISPLAY2', encoder: 'quicksync', codec: 'h264_qsv' });
  const refresh = () => page.evaluate(() => document.dispatchEvent(new Event('visibilitychange')));
  await refresh();
  await card.getByText(strings.streaming).waitFor();
  assert.match(await card.innerText(), /Intel VF · DISPLAY2/);
  assert.match(await card.innerText(), /quicksync · h264_qsv/);
  await card.getByText(strings.waiting).waitFor();
  Object.assign(video, { diagnostic: 'gpu_mismatch', encoderLatencyP95Ms: 3.141, encodedFps: 59.94, encoderSamples: 60 });
  await refresh();
  await card.getByText(strings.gpu_mismatch).waitFor();
  assert.match(await card.innerText(), /3\.14 ms · 60 个样本/);
  assert.match(await card.innerText(), /59\.9 fps/);
  assert.equal(await card.getByRole('link').getAttribute('href'), './troubleshooting#logs');
  await page.route(origin + '/api/video-status', route => route.fulfill({ status: 401 }));
  await refresh();
  await card.getByText(strings.read_failed).waitFor();
  assert.doesNotMatch(await card.innerText(), /h264_qsv|Intel VF|59\.9 fps/);
});

async function submit(page, button, path) {
  const response = page.waitForResponse(r => r.url() === origin + path && r.request().method() === 'POST');
  await button.click();
  await response;
}

for (const locale of ['en', 'zh']) {
  test('Files shows local values and omits them from saves in ' + locale, async t => {
    const paths = {
      file_apps: 'apps-local.json', credentials_file: 'credentials/admin.json',
      log_path: 'local.log', pkey: 'private.pem', cert: 'host.pem', file_state: 'pairing.json'
    };
    const settings = { ...paths, allow_elevated_commands: 'enabled', origin_web_ui_allowed: 'lan' };
    const { page, messages, posts } = await open(t, '/config.html#files', locale, settings);
    const files = page.locator('#files');
    await files.getByText(messages.config.local_files_note).waitFor();
    for (const [key, value] of Object.entries(paths)) {
      const field = files.locator('#' + key);
      assert.equal(await field.inputValue(), value);
      assert.equal(await field.isEditable(), false);
    }
    assert.match(await files.locator('#allow_elevated_commands').innerText(), /allow_elevated_commands = enabled/);
    await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
    assert.equal(posts[0].body.origin_web_ui_allowed, 'lan');
    for (const key of [...Object.keys(paths), 'allow_elevated_commands']) {
      assert.equal(Object.hasOwn(posts[0].body, key), false);
    }
  });
}

test('secure defaults render in the network tab and exceptions display localized warnings', async t => {
  const {page, messages, posts} = await open(t, '/config.html#network', 'zh');
  const field = name => page.locator('#' + name);
  assert.equal(await field('origin_web_ui_allowed').inputValue(), 'pc');
  assert.equal(await field('lan_encryption_mode').inputValue(), '2');
  assert.equal(await field('wan_encryption_mode').inputValue(), '2');
  assert.equal(await field('upnp').isChecked(), false);
  assert.equal(await page.locator('#network .alert-warning').count(), 0);
  await field('origin_web_ui_allowed').selectOption('lan');
  await field('lan_encryption_mode').selectOption('1');
  await field('upnp').check();
  for (const key of ['lan_admin_warning', 'encryption_warning', 'upnp_warning']) {
    await page.getByText(messages.config[key], {exact: true}).waitFor();
  }
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts[0].body.origin_web_ui_allowed, 'lan');
  assert.equal(posts[0].body.lan_encryption_mode, '1');
  assert.equal(posts[0].body.upnp, 'enabled');
});

test('Steam driver installation is enabled by default and toggles independently of audio streaming', async t => {
  const {page, messages, posts} = await open(t, '/config.html#av');
  const driver = page.locator('#install_steam_audio_drivers');
  assert.equal(await driver.isChecked(), true);
  assert.equal(await page.locator('#stream_audio').isChecked(), true);
  assert.equal(await page.locator('label[for="install_steam_audio_drivers"] .form-text').innerText(), messages._common.enabled_def_cbox);
  await page.locator('#audio_sink option[value="{audio-id-2}"]').waitFor({ state: 'attached' });
  await page.locator('#output_name option[value="{display-id-2}"]').waitFor({ state: 'attached' });
  await page.locator('#audio_sink').selectOption('{audio-id-2}');
  await page.locator('#output_name').selectOption('{display-id-2}');
  await driver.uncheck();
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts[0].body.install_steam_audio_drivers, 'disabled');
  assert.equal(posts[0].body.audio_sink, '{audio-id-2}');
  assert.equal(posts[0].body.output_name, '{display-id-2}');
});

test('saving a legacy configuration keeps explicit compatibility settings', async t => {
  const legacy = {
    origin_web_ui_allowed: 'lan', lan_encryption_mode: '0', wan_encryption_mode: '1',
    port: '50000', install_steam_audio_drivers: 'disabled'
  };
  const {page, messages, posts} = await open(t, '/config.html#network', 'en', legacy);
  await page.getByText(messages.config.encryption_warning, {exact: true}).waitFor();
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  for (const [key, value] of Object.entries(legacy)) assert.equal(posts[0].body[key], value);
});

test('a failed security settings write never triggers the requested restart', async t => {
  const {page, messages} = await open(t, '/config.html#network');
  await page.locator('#origin_web_ui_allowed').waitFor();
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  const apply = page.locator('.buttons .btn-success');
  await apply.waitFor();
  // Apply saves the latest form values again before it requests a restart.
  await page.route(origin + '/api/config', route => route.fulfill({status: 500, json: {status: false}}));
  await submit(page, apply, '/api/config');
  await page.getByText(messages.config.save_failed, {exact: true}).waitFor();
  assert.equal(await apply.count(), 0);
  assert.equal(await page.locator('.alert-success').count(), 0);
  // The shared fixture rejects any unexpected call, including /api/restart.
});

test('PIN approval displays the peer, respects cancellation and binds the approved request', async t => {
  const {page, dialogs, pending, posts, confirm} = await open(t, '/pin.html');
  assert.equal(await page.locator('[href="#OTP"]').count(), 0);
  await page.fill('#pin-input', '1234');
  const button = page.locator('#form button');
  const rejected = page.waitForEvent('dialog');
  await button.click();
  await rejected;
  assert.equal(dialogs[0][0], 'confirm');
  assert.ok(dialogs[0][1].includes(pending.address));
  assert.equal(posts.length, 0);
  pending.request_id = 'second-request';
  confirm();
  await submit(page, button, '/api/pin');
  await page.locator('#status .alert-success').waitFor();
  assert.equal(posts.length, 1);
  assert.equal(posts[0].body.request_id, pending.request_id);
});

for (const windowsGamepad of [false, true]) {
  test('effective full access needs confirmation with windowsGamepad=' + windowsGamepad, async t => {
    const {page, messages, dialogs, posts, confirm} = await open(t, '/pin.html#PIN', 'zh', { windowsGamepad });
    await page.locator('#client-list .btn-primary').click();
    assert.equal(await page.locator('#allow_client_commands').isChecked(), false);
    const controls = page.locator('#client-list button.btn-outline-secondary');
    for (let remaining = windowsGamepad ? 9 : 8; remaining; --remaining) {
      assert.equal(await controls.count(), remaining);
      await controls.first().click();
    }
    const save = page.locator('#client-list .btn-success:has(.fa-check)');
    await save.click();
    assert.deepEqual(dialogs, [['confirm', messages.pin.confirm_full_access]]);
    assert.equal(posts.length, 0);
    confirm();
    await submit(page, save, '/api/clients/update');
    assert.equal(posts.length, 1);
    assert.equal(posts[0].body.perm, windowsGamepad ? 0x07131F00 : 0x07131E00);
    assert.equal(posts[0].body.confirm_full_access, true);
    assert.equal(posts[0].body.allow_client_commands, false);
  });
}

test('keyboard and clipboard read can be selected without launch, write or other input', async t => {
  const {page, messages, dialogs, posts} = await open(t, '/pin.html#PIN');
  await page.locator('#client-list .btn-primary').click();
  for (const key of ['input_kbd', 'clipboard_read']) {
    await page.getByRole('button', {name: messages.permissions[key], exact: true}).click();
  }
  await submit(page, page.locator('#client-list .btn-success:has(.fa-check)'), '/api/clients/update');
  assert.deepEqual(dialogs, []);
  assert.equal(posts[0].body.perm, 0x03021000);
  assert.equal(posts[0].body.confirm_full_access, false);
});

test('default Windows builds hide gamepad controls and preserve previous settings', async t => {
  const {page, messages, posts} = await open(t, '/config.html#input', 'zh', { gamepad: 'ds4' });
  await page.getByText(messages.config.gamepad_unavailable).waitFor();
  assert.equal(await page.locator('#gamepad, #controller').count(), 0);
  await page.locator('#keyboard').waitFor();
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts[0].body.gamepad, 'ds4');
  assert.equal(Object.hasOwn(posts[0].body, 'windowsGamepad'), false);
  await page.goto(origin + '/apps.html');
  await page.getByRole('button', { name: messages.apps.add_new }).click();
  await page.locator('#appName').waitFor();
  assert.equal(await page.locator('#gamepad').count(), 0);
});

test('a ViGEm-enabled build offers gamepad settings and per-app overrides', async t => {
  const {page, messages} = await open(t, '/config.html#input', 'en', { windowsGamepad: true });
  await page.locator('#controller').waitFor();
  await page.locator('#gamepad').waitFor();
  await page.goto(origin + '/apps.html');
  await page.getByRole('button', { name: messages.apps.add_new }).click();
  await page.locator('#gamepad').waitFor();
});

const displayPath = '/api/physical-display';
const savedProfile = {
  enabled: true, phase: 'tv', tvId: 'tv-12345678', plugId: 'plug-87654321',
  hotkey: 'Ctrl+Alt+Shift+Y', hotkeyActive: true, hdr: true
};
const refreshDisplay = page => page.evaluate(() => document.dispatchEvent(new Event('visibilitychange')));

test('TV setup binds distinct IDs, identifies active displays and confirms only the current trial', async t => {
  const {page, messages, commands, posts, display} = await open(t, '/index.html', 'zh', { headless_mode: 'enabled' });
  const strings = messages.physical_display;
  const card = page.locator('#physical-display');
  const button = key => card.getByRole('button', { name: strings[key], exact: true });
  const send = key => submit(page, button(key), displayPath);
  await button('setup').click();
  assert.match(await card.innerText(), /headless_mode/);
  assert.equal(await button('preview').isDisabled(), true);
  await send('identify');
  assert.deepEqual(posts.at(-1).body, { action: 'identify' });
  await card.locator('#tvId').selectOption(savedProfile.tvId);
  assert.equal(await card.locator('#plugId option[value="tv-12345678"]').isDisabled(), true);
  await card.locator('#plugId').selectOption(savedProfile.plugId);
  assert.match(await card.innerText(), /2560 × 1440 · 59\.94\sHz/);
  assert.match(await card.innerText(), /3840 × 2160 · 60\sHz/);
  await card.locator('summary').last().click();
  assert.ok((await card.innerText()).includes(strings.preferred));
  assert.equal(await card.locator('#plug-hdr').isChecked(), false);
  await card.locator('#plug-hdr').check();
  await card.locator('#tv-hotkey').selectOption(savedProfile.hotkey);
  await refreshDisplay(page);
  commands.push({ status: false, error: 'initial_tv_only' });
  await send('preview');
  await card.getByText(strings.errors.initial_tv_only).waitFor();
  assert.deepEqual(posts.at(-1).body, {
    action: 'preview', tvId: savedProfile.tvId, plugId: savedProfile.plugId, hotkey: savedProfile.hotkey, hdr: true
  });
  commands.push({ ...savedProfile, phase: 'preview', seconds: 15, previewId: 'trial-1' });
  await send('preview');
  await card.getByRole('timer').waitFor();
  assert.match(await card.getByRole('timer').innerText(), /15/);
  assert.equal(await button('disable').count(), 0);
  commands.push({ phase: 'off', enabled: false, tvId: '', plugId: '' });
  await send('rollback');
  assert.deepEqual(posts.at(-1).body, { action: 'cancel', previewId: 'trial-1' });
  await button('setup').click();
  await card.locator('#tvId').selectOption(savedProfile.tvId);
  await card.locator('#plugId').selectOption(savedProfile.plugId);
  await card.locator('#tv-hotkey').selectOption(savedProfile.hotkey);
  await card.locator('#plug-hdr').check();
  commands.push({ ...savedProfile, phase: 'preview', seconds: 12, previewId: 'trial-2' });
  await send('preview');
  await button('confirm').waitFor();
  commands.push({ phase: 'tv' });
  await send('confirm');
  assert.deepEqual(posts.at(-1).body, { action: 'confirm', previewId: 'trial-2' });
  await card.getByText(strings.saved).waitFor();
  assert.equal(await card.locator('kbd').innerText(), savedProfile.hotkey);
  display.devices.push({ ...display.devices[1] });
  await refreshDisplay(page);
  await card.getByText(strings.unavailable).waitFor();
  await button('edit').click();
  assert.equal(await button('preview').isDisabled(), true);
  display.devices.splice(1);
  await refreshDisplay(page);
  await card.getByText(strings.errors.missing).waitFor();
  assert.equal(await button('preview').isDisabled(), true);
});

test('host rollback, lost authentication and expired trials do not trigger commands', async t => {
  const {page, messages, display, posts} = await open(t, '/index.html');
  const card = page.locator('#physical-display');
  const strings = messages.physical_display;
  await card.getByText(strings.setup).waitFor();
  Object.assign(display, savedProfile, { phase: 'preview', seconds: 1, previewId: 'active' });
  await refreshDisplay(page);
  await card.getByRole('timer').waitFor();
  display.issue = 'apply_failed';
  await refreshDisplay(page);
  await card.getByText(strings.errors.apply_failed).waitFor();
  assert.equal(await card.getByText(strings.confirm).isDisabled(), true);
  display.issue = '';
  Object.assign(display, { phase: 'off', enabled: false });
  await card.getByText(strings.ended).waitFor();
  assert.equal(await card.getByText(strings.confirm).count(), 0);
  Object.assign(display, savedProfile);
  await refreshDisplay(page);
  await card.getByText(strings.lock).waitFor();
  await page.route(origin + displayPath, route => route.fulfill({ status: 401, json: { status: false } }));
  await refreshDisplay(page);
  await card.getByText(strings.refresh).waitFor();
  assert.doesNotMatch(await card.innerText(), /DISPLAY1|Same model|87654321/);
  assert.equal(posts.length, 0);
});

test('takeover requires confirmation, locks the TV, and Auto and remove are explicit', async t => {
  const {page, messages, display, dialogs, posts, commands, confirm} = await open(t, '/index.html');
  const card = page.locator('#physical-display');
  const strings = messages.physical_display;
  const button = key => card.getByRole('button', { name: strings[key], exact: true });
  await button('setup').waitFor();
  Object.assign(display, savedProfile, { hotkeyActive: false });
  await refreshDisplay(page);
  await button('lock').waitFor();
  assert.ok((await card.innerText()).includes(strings.unregistered));
  commands.push({ status: false, error: 'takeover_required' });
  await submit(page, button('lock'), displayPath);
  await card.getByText(strings.errors.takeover_required).waitFor();
  assert.deepEqual(posts[0].body, { action: 'lock' });
  Object.assign(display, { phase: 'reconnecting', seconds: 8, capture: 'DISPLAY2',
    requested: { width: 1920, height: 1080, millihertz: 120000, hdr: false } });
  await refreshDisplay(page);
  await button('takeover').waitFor();
  assert.match(await card.innerText(), /1920 × 1080 · 120\sHz · SDR/);
  assert.equal(await button('disable').count(), 0);
  await button('takeover').click();
  assert.deepEqual(dialogs, [['confirm', strings.confirm_takeover]]);
  assert.equal(posts.length, 1);
  confirm();
  commands.push({ phase: 'tv', locked: true });
  await submit(page, button('takeover'), displayPath);
  assert.deepEqual(posts.at(-1).body, { action: 'lock', takeover: true });
  await button('restore').waitFor();
  commands.push({ locked: false });
  await submit(page, button('auto'), displayPath);
  assert.deepEqual(posts.at(-1).body, { action: 'auto' });
  commands.push({ phase: 'off', enabled: false });
  await submit(page, button('disable'), displayPath);
  assert.deepEqual(dialogs.at(-1), ['confirm', strings.confirm_disable]);
  assert.deepEqual(posts.at(-1).body, { action: 'disable' });
  await button('setup').waitFor();
});

test('DPI scaling and relative mouse sensitivity save independently globally and per client', async t => {
  const { page, posts } = await open(t, '/config.html#av', 'zh');
  const dpi = page.locator('#dd_dpi_scale');
  assert.equal(await dpi.inputValue(), '0');
  await dpi.selectOption('200');
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts.at(-1).body.dd_dpi_scale, '200');
  assert.equal(Object.hasOwn(posts.at(-1).body, 'mouse_sensitivity'), false);

  await page.goto(origin + '/config.html#input');
  const sensitivity = page.locator('#mouse_sensitivity');
  assert.equal(await sensitivity.inputValue(), '1');
  await sensitivity.fill('1.6');
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts.at(-1).body.dd_dpi_scale, '200');
  assert.equal(posts.at(-1).body.mouse_sensitivity, 1.6);

  await page.goto(origin + '/config.html#av');
  await dpi.selectOption('0');
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(Object.hasOwn(posts.at(-1).body, 'dd_dpi_scale'), false);
  assert.equal(posts.at(-1).body.mouse_sensitivity, 1.6);

  await page.goto(origin + '/pin.html#PIN');
  await page.locator('#client-list .btn-primary').click();
  assert.equal(await page.locator('#client_dpi_scale').inputValue(), '-1');
  assert.equal(await page.locator('#client_mouse_sensitivity').inputValue(), '');
  await page.locator('#client_dpi_scale').selectOption('300');
  await page.locator('#client_mouse_sensitivity').fill('1.8');
  await submit(page, page.locator('#client-list .btn-success:has(.fa-check)'), '/api/clients/update');
  assert.equal(posts.at(-1).body.dpi_scale, 300);
  assert.equal(posts.at(-1).body.mouse_sensitivity, 1.8);
});
