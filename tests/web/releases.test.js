import test from 'node:test'
import assert from 'node:assert/strict'
import { checkUpdates } from '../../src_assets/common/assets/web/releases.js'

const dev = '0.1.0-dev'
const api = 'https://api.github.com/repos/elyska-oss/Soltstlan/releases'
const release = tag => ({
  tag_name: tag,
  html_url: 'https://github.com/elyska-oss/Soltstlan/releases/tag/' + tag,
  draft: false,
  prerelease: tag.includes('-'),
})
const response = (value, status = 200) => async () => Response.json(value, { status })

test('404 and an empty channel do not imply an available or installed release', async () => {
  assert.deepEqual(await checkUpdates(dev, false, response({}, 404)), { status: 'no_release' })
  assert.deepEqual(await checkUpdates(dev, true, response([])), { status: 'no_release' })
})

test('an offline host, rate limit or invalid JSON can still show its local version', async () => {
  for (const request of [async () => { throw new Error('offline') }, response({}, 403), async () => new Response('<html>')]) {
    assert.deepEqual(await checkUpdates(dev, false, request), { status: 'unavailable' })
  }
})

test('a stable build upgrades the same development version and never follows a redirect', async () => {
  const stable = release('v0.1.0')
  let requested
  const result = await checkUpdates(dev, 'disabled', async (url, options) => {
    requested = [url, options.redirect, options.credentials]
    return Response.json(stable)
  })
  assert.deepEqual(requested, [api + '/latest', 'error', 'omit'])
  assert.deepEqual(result.updates, [stable])
  assert.equal((await checkUpdates('0.1.0', false, response(stable))).status, 'up_to_date')
})

test('ignore foreign URLs, drafts, malformed releases and previews without opt-in', async () => {
  const foreign = { ...release('v9.0.0'), html_url: 'https://github.com/ClassicOldSong/Apollo/releases/tag/v9.0.0' }
  const draft = { ...release('v9.0.0'), draft: true }
  const preview = release('v0.2.0-rc.1')
  for (const value of [foreign, draft, preview, release('not-a-version'), null]) {
    assert.equal((await checkUpdates(dev, 'false', response(value))).updates, undefined)
  }
  const result = await checkUpdates(dev, 'enabled', response([foreign, draft, preview, release('v0.2.0-alpha.1')]))
  assert.deepEqual(result.updates, [preview])
})

test('a stable release supersedes earlier previews', async () => {
  const stable = release('v0.2.0')
  const result = await checkUpdates(dev, true, response([release('v0.2.0-rc.1'), stable]))
  assert.deepEqual(result.updates, [stable])
})
