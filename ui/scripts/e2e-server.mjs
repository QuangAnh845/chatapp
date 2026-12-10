import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { mkdtemp, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { createBridge } from '../bridge/server.mjs'

const temporary = await mkdtemp(join(tmpdir(), 'chatapp-ui-'))
const database = join(temporary, 'accounts.sqlite3')
let cpp, bridge
let stopping = false
async function stop() {
  if (stopping) return
  stopping = true
  if (bridge) await bridge.close()
  if (cpp && cpp.exitCode === null) {
    const ended = once(cpp, 'exit')
    cpp.kill('SIGTERM')
    await ended
  }
  await rm(temporary, { recursive: true, force: true })
}
for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, () => { void stop() })
try {
  const seed = spawn(resolve('../build/seed_users'), [database], { stdio: 'ignore' })
  if ((await once(seed, 'exit'))[0] !== 0) throw new Error('Cannot create test accounts')
  cpp = spawn(resolve('../build/chat_server'), ['127.0.0.1', '0', database], { stdio: ['ignore', 'pipe', 'pipe'] })
  cpp.stderr.resume()
  const tcpPort = await new Promise((resolve, reject) => {
    let output = ''
    cpp.stdout.on('data', data => {
      output += data
      const match = output.match(/LISTENING 127\.0\.0\.1 (\d+)/)
      if (match) resolve(Number(match[1]))
    })
    cpp.once('exit', () => reject(new Error('Test chat server exited before listening')))
    cpp.once('error', reject)
  })
  bridge = createBridge({ tcpPort, serve: true })
  bridge.server.listen(Number(process.env.UI_TEST_PORT ?? 5173), '127.0.0.1')
  await once(bridge.server, 'listening')
  console.log('UI test server ready')
} catch (error) {
  console.error(error.message)
  await stop()
  process.exitCode = 1
}
