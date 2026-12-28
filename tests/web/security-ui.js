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
  allow_client_commands: false, always_use_virtual_display: false, enable_legacy_ordering: true
};
let browser;
before(async () => {
  browser = await chromium.launch(process.platform === 'win32' ? { channel: 'msedge' } : {});
});
after(async () => browser?.close());

async function open(t, path, locale = 'en', config = {}) {
  const page = await browser.newPage({ serviceWorkers: 'block' });
  page.setDefaultTimeout(8000);
  const messages = JSON.parse(readFileSync(resolve(web, 'assets/locale', locale + '.json')));
  const errors = [];
  const dialogs = [];
  const posts = [];
  const pending = { request_id: 'fixture-request', address: '192.0.2.11' };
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
      if (request.method() === 'POST' && ['/api/config', '/api/pin', '/api/clients/update'].includes(url.pathname)) {
        posts.push({ path: url.pathname, body: request.postDataJSON() });
        return route.fulfill({ json: { status: true } });
      }
      const data = {
        '/api/configLocale': { locale },
        '/api/config': { status: true, platform: 'windows', ...config },
        '/api/clients/list': { status: true, platform: 'windows', named_certs: [device] },
        '/api/pin': pending
      };
      if (Object.hasOwn(data, url.pathname)) return route.fulfill({ json: data[url.pathname] });
      const file = resolve(web, '.' + url.pathname);
      if (file.startsWith(web + sep) && /^\/(assets\/|images\/|config\.html$|pin\.html$)/.test(url.pathname)) {
        return route.fulfill({ path: file });
      }
    }
    errors.push('Unexpected request ' + url.pathname);
    return route.abort();
  });
  await page.goto(origin + path);
  await page.locator('#app:not([v-cloak])').waitFor();
  return { page, messages, dialogs, posts, pending, confirm: () => { approve = true; } };
}

async function submit(page, button, path) {
  const response = page.waitForResponse(r => r.url() === origin + path && r.request().method() === 'POST');
  await button.click();
  await response;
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

test('Steam driver installation is opt-in independently of audio streaming', async t => {
  const {page, messages, posts} = await open(t, '/config.html#av');
  const driver = page.locator('#install_steam_audio_drivers');
  assert.equal(await driver.isChecked(), false);
  assert.equal(await page.locator('#stream_audio').isChecked(), true);
  assert.equal(await page.locator('label[for="install_steam_audio_drivers"] .form-text').innerText(), messages._common.disabled_def_cbox);
  await driver.check();
  await submit(page, page.locator('.buttons .btn-primary'), '/api/config');
  assert.equal(posts[0].body.install_steam_audio_drivers, 'enabled');
});

test('saving a legacy configuration keeps explicit compatibility settings', async t => {
  const legacy = {
    origin_web_ui_allowed: 'lan', lan_encryption_mode: '0', wan_encryption_mode: '1',
    port: '50000', install_steam_audio_drivers: 'enabled'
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
  const {page, dialogs, pending, posts, confirm} = await open(t, '/pin.html#PIN');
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

test('effective full access needs confirmation even without reserved file permissions', async t => {
  const {page, messages, dialogs, posts, confirm} = await open(t, '/pin.html#PIN', 'zh');
  await page.locator('#client-list .btn-primary').click();
  assert.equal(await page.locator('#allow_client_commands').isChecked(), false);
  const controls = page.locator('#client-list button.btn-outline-secondary');
  assert.equal(await controls.count(), 9);
  for (let remaining = 9; remaining; --remaining) {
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
  assert.equal(posts[0].body.perm, 0x07131F00);
  assert.equal(posts[0].body.confirm_full_access, true);
  assert.equal(posts[0].body.allow_client_commands, false);
});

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
