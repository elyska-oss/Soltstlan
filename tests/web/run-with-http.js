// Serve the download fixtures on loopback for the Windows unit test process.
import { spawn } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { createServer } from 'node:http'

const files = new Map(['hello.txt', 'hello-redirect.txt'].map(name => [
  '/' + name, readFileSync(new URL('../fixtures/http/' + name, import.meta.url)),
]))
const server = createServer((req, res) => {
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
