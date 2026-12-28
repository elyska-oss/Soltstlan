import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import test from 'node:test'

test('host sources exclude local clients, recordings and private key files', () => {
  const paths = execFileSync('git', ['ls-files', '-z'], { encoding: 'utf8' }).split('\0')
  const privateFiles = /(?:^|\/)(?:\.local|soltstlan-config|credentials)\/|(?:^|\/)(?:\.env(?:\.(?!example$).+)?|id_rsa|id_ed25519)$|\.(?:key|pem|pfx|p12|cred|jsonl|dmp)$/i
  assert.deepEqual(paths.filter(path => privateFiles.test(path)), [])
  assert.deepEqual(paths.filter(path => /^tests\/(?:stream\/|security\/physical-plug\.)/.test(path)),
    ['tests/stream/host-package.test.mjs'])
})

test('standard Windows installation includes only host executables and diagnostics', () => {
  const cmake = readFileSync('cmake/packaging/windows.cmake', 'utf8')
  const targets = Array.from(cmake.matchAll(/install\(TARGETS\s+([^)]*?)\s+RUNTIME\b/gi), match => match[1])
  assert.deepEqual(targets.sort(), ['audio-info', 'dxgi-info', 'sunshine', 'sunshinesvc'])
  assert.doesNotMatch(cmake, /\btests\//i)
})
