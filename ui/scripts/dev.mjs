import { spawn } from 'node:child_process'

const children = [
  spawn(process.execPath, ['bridge/server.mjs'], { stdio: 'inherit' }),
  spawn(process.execPath, ['node_modules/vite/bin/vite.js'], { stdio: 'inherit' }),
]
let stopping = false
const stop = () => {
  if (stopping) return
  stopping = true
  for (const child of children) child.kill('SIGTERM')
}
for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, stop)
for (const child of children) {
  child.on('error', () => { process.exitCode = 1; stop() })
  child.on('exit', code => { if (code) process.exitCode = code; stop() })
}
