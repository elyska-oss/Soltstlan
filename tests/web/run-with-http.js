// Serve the download fixtures on loopback for the Windows unit test process.
import { spawn } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { createServer } from 'node:http'

const files = new Map(['hello.txt', 'hello-redirect.txt'].map(name => [
  '/' + name, readFileSync(new URL('../fixtures/http/' + name, import.meta.url)),
]))
const megabyte = Buffer.alloc(1024 * 1024, 0x0a)
const server = createServer((req, res) => {
  if (['/at-limit', '/too-large', '/too-large-chunked'].includes(req.url)) {
    const extra = req.url === '/at-limit' ? '' : '!'
    if (req.url !== '/too-large-chunked') {
      res.setHeader('Content-Length', 20 * megabyte.length + extra.length)
    }
    for (let i = 0; i < 20; ++i) res.write(megabyte)
    return res.end(extra)
  }
  if (!files.has(req.url)) return res.writeHead(404).end()
  res.end(files.get(req.url))
})
server.listen(0, '127.0.0.1', () => {
  const [exe, ...args] = process.argv.slice(2)
  const child = spawn(exe, args, {
    stdio: 'inherit',
    env: { ...process.env, SOLTSTLAN_TEST_HTTP: 'http://127.0.0.1:' + server.address().port },
  })
  child.on('error', console.error)
  child.on('close', code => {
    process.exitCode = code ?? 1
    server.close()
  })
})
