import http from 'node:http'
import net from 'node:net'
import { readFile, stat } from 'node:fs/promises'
import { dirname, extname, relative, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { WebSocket, WebSocketServer } from 'ws'
import { encodeFrame, FrameDecoder, MAX_PAYLOAD } from './framing.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const MAX_QUEUED = 1024 * 1024
const contentTypes = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml', '.png': 'image/png',
  '.ico': 'image/x-icon', '.woff2': 'font/woff2' }

export function createBridge({ tcpHost = '127.0.0.1', tcpPort = 5555, serve = false,
  dist = resolve(here, '../dist'), allowedOrigins = [] } = {}) {
  const activeSockets = new Set()
  const server = http.createServer(async (request, response) => {
    response.setHeader('X-Content-Type-Options', 'nosniff')
    response.setHeader('Referrer-Policy', 'same-origin')
    if (request.url === '/health') {
      response.writeHead(200, { 'Content-Type': 'application/json' })
      response.end('{"ok":true}')
      return
    }
    if (!serve || !['GET', 'HEAD'].includes(request.method)) {
      response.writeHead(404).end('Not found')
      return
    }
    try {
      const pathname = decodeURIComponent(new URL(request.url, 'http://localhost').pathname)
      const filename = resolve(dist, `.${pathname === '/' ? '/index.html' : pathname}`)
      const pathWithinDist = relative(dist, filename)
      if (pathWithinDist.startsWith('..') || !contentTypes[extname(filename)]) {
        response.writeHead(404).end('Not found')
        return
      }
      if (!(await stat(filename)).isFile()) throw new Error('Not a file')
      const data = await readFile(filename)
      response.writeHead(200, { 'Content-Type': contentTypes[extname(filename)],
        'Cache-Control': extname(filename) === '.html' ? 'no-cache' : 'public, max-age=3600' })
      response.end(request.method === 'HEAD' ? undefined : data)
    } catch {
      response.writeHead(404).end('Not found. Run npm run build before npm start.')
    }
  })
  const webSockets = new WebSocketServer({ noServer: true, maxPayload: MAX_PAYLOAD,
    perMessageDeflate: false })

  server.on('upgrade', (request, socket, head) => {
    const port = server.address()?.port
    const origins = new Set([`http://127.0.0.1:${port}`, `http://localhost:${port}`,
      ...(!serve ? ['http://127.0.0.1:5173', 'http://localhost:5173'] : []), ...allowedOrigins])
    if (request.url !== '/socket' || !origins.has(request.headers.origin) || webSockets.clients.size >= 64) {
      socket.end('HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n')
      return
    }
    webSockets.handleUpgrade(request, socket, head, client => webSockets.emit('connection', client))
  })

  webSockets.on('connection', client => {
    const tcp = net.createConnection({ host: tcpHost, port: tcpPort })
    activeSockets.add(tcp)
    const decoder = new FrameDecoder()
    const utf8 = new TextDecoder('utf-8', { fatal: true })
    const send = message => {
      if (client.readyState === WebSocket.OPEN) client.send(JSON.stringify(message))
    }
    const fail = code => {
      send({ type: 'BRIDGE_ERROR', payload: { code } })
      client.close(1011, code)
      tcp.destroy()
    }
    const connectTimer = setTimeout(() => fail('TCP_UNAVAILABLE'), 5000)
    send({ type: 'BRIDGE_STATUS', payload: { state: 'connecting' } })
    tcp.on('connect', () => {
      clearTimeout(connectTimer)
      send({ type: 'BRIDGE_STATUS', payload: { state: 'connected' } })
    })
    tcp.on('data', chunk => {
      try {
        for (const payload of decoder.push(chunk)) {
          if (client.bufferedAmount + payload.length > MAX_QUEUED) {
            fail('SLOW_CONSUMER')
            return
          }
          if (client.readyState === WebSocket.OPEN) client.send(utf8.decode(payload))
        }
      } catch {
        fail('INVALID_SERVER_FRAME')
      }
    })
    tcp.on('error', () => fail('TCP_UNAVAILABLE'))
    tcp.on('close', () => {
      clearTimeout(connectTimer)
      activeSockets.delete(tcp)
      send({ type: 'BRIDGE_STATUS', payload: { state: 'disconnected' } })
      client.close(1000, decoder.pending ? 'Incomplete TCP frame' : 'TCP closed')
    })
    client.on('message', (payload, binary) => {
      if (binary || tcp.connecting || tcp.destroyed) {
        fail('INVALID_CLIENT_MESSAGE')
        return
      }
      try {
        const encoded = encodeFrame(payload)
        if (tcp.writableLength + encoded.length > MAX_QUEUED) {
          fail('SLOW_CONSUMER')
          return
        }
        tcp.write(encoded)
      } catch {
        fail('INVALID_CLIENT_MESSAGE')
      }
    })
    client.on('error', () => tcp.destroy())
    client.on('close', () => {
      clearTimeout(connectTimer)
      tcp.destroy()
    })
  })

  return {
    server,
    async close() {
      for (const client of webSockets.clients) client.terminate()
      for (const tcp of activeSockets) tcp.destroy()
      await new Promise(resolve => webSockets.close(resolve))
      await new Promise(resolve => server.close(resolve))
    },
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const serve = process.argv.includes('--serve')
  const port = Number(process.env.UI_PORT ?? (serve ? 5173 : 4781))
  const tcpPort = Number(process.env.CHAT_PORT ?? 5555)
  if (![port, tcpPort].every(value => Number.isInteger(value) && value >= 1 && value <= 65535)) {
    throw new Error('UI_PORT and CHAT_PORT must be valid ports')
  }
  const bridge = createBridge({ tcpHost: process.env.CHAT_HOST ?? '127.0.0.1', tcpPort, serve })
  bridge.server.on('error', error => {
    console.error(`Cannot start UI bridge: ${error.code ?? 'unknown error'}`)
    process.exitCode = 1
  })
  bridge.server.listen(port, '127.0.0.1', () => console.log(`Chatapp ${serve ? 'UI' : 'bridge'}: http://127.0.0.1:${port}`))
  for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, () => {
    void bridge.close()
  })
}
