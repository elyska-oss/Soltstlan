import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'
import { driverMessage, readVideoStatus } from '../../src_assets/common/assets/web/video-status.js'

test('video status uses an uncached local request and rejects expired sessions', async () => {
  const live = { status: true, encoder: 'quicksync', codec: 'h264_qsv' }
  const result = await readVideoStatus(async (url, options) => {
    assert.equal(url, './api/video-status')
    assert.equal(options.redirect, 'error')
    assert.equal(options.cache, 'no-store')
    return Response.json(live)
  })
  assert.deepEqual(result, live)
  await assert.rejects(readVideoStatus(async () => new Response(null, { status: 401 })))
  await assert.rejects(readVideoStatus(async () => Response.json({ status: false })))
})

test('English and Chinese expose the same diagnostics for Windows driver states', () => {
  const messages = locale => JSON.parse(readFileSync('src_assets/common/assets/web/public/assets/locale/' + locale + '.json')).video_status
  const en = messages('en')
  const zh = messages('zh')
  assert.deepEqual(Object.keys(zh).sort(), Object.keys(en).sort())
  for (const [code, key] of [[0, 'ready'], [-1, 'unavailable'], [-2, 'incompatible'], [-3, 'watchdog_failed'], [1, 'unknown']]) {
    assert.equal(driverMessage(code), 'video_status.' + key)
    assert.ok(en[key] && zh[key])
  }
  assert.equal(driverMessage(undefined), 'video_status.unknown')
})
