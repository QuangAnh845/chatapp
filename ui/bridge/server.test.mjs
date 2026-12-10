import { test } from 'node:test'
import assert from 'node:assert/strict'
import net from 'node:net'
import { once } from 'node:events'
import { WebSocket } from 'ws'
import { createBridge } from './server.mjs'
import { encodeFrame, FrameDecoder } from './framing.mjs'

function inbox(client) {
  const queued = [], waiting = []
  client.on('message', data => {
    const value = JSON.parse(data.toString())
    if (waiting.length) waiting.shift()(value)
    else queued.push(value)
  })
  return async function next(type) {
    while (true) {
      const value = queued.length ? queued.shift() : await new Promise((resolve, reject) => {
        const callback = value => { clearTimeout(timeout); resolve(value) }
        const timeout = setTimeout(() => { waiting.splice(waiting.indexOf(callback), 1); reject(new Error('Message timeout')) }, 3000)
        waiting.push(callback)
      })
      if (!type || value.type === type) return value
    }
  }
}

async function fixtures(t, onConnect) {
  const peers = new Set()
  const upstream = net.createServer(peer => {
    peers.add(peer)
    peer.on('error', () => {})
    peer.on('close', () => peers.delete(peer))
    onConnect?.(peer)
  })
  upstream.listen(0, '127.0.0.1')
  await once(upstream, 'listening')
  const bridge = createBridge({ tcpPort: upstream.address().port, allowedOrigins: ['http://chatapp.test'] })
  bridge.server.listen(0, '127.0.0.1')
  await once(bridge.server, 'listening')
  t.after(async () => {
    await bridge.close()
    for (const peer of peers) peer.destroy()
    await new Promise(resolve => upstream.close(resolve))
  })
  const url = `ws://127.0.0.1:${bridge.server.address().port}/socket`
  return { url, bridge, upstream }
}

test('bridge translates real framed TCP in both directions, including fragmented Unicode', async t => {
  const received = []
  const { url } = await fixtures(t, peer => {
    const decoder = new FrameDecoder()
    peer.write(encodeFrame(JSON.stringify({ type: 'HELLO', payload: {} })))
    peer.on('data', data => {
      for (const body of decoder.push(data)) {
        const message = JSON.parse(body.toString())
        received.push(message)
        const response = encodeFrame(JSON.stringify({ type: 'RESPONSE', request_id: message.request_id,
          payload: { result: message.payload } }))
        peer.write(response.subarray(0, 2))
        peer.write(response.subarray(2, 11))
        peer.write(response.subarray(11))
      }
    })
  })
  const client = new WebSocket(url, { origin: 'http://chatapp.test' })
  const next = inbox(client)
  t.after(() => client.terminate())
  await once(client, 'open')
  await next('HELLO')
  const message = { version: 1, type: 'ECHO', request_id: 'ui-test', payload: { text: 'Xin chào 👋' } }
  client.send(JSON.stringify(message))
  assert.deepEqual((await next('RESPONSE')).payload.result, message.payload)
  assert.deepEqual(received, [message])
})

test('each browser connection gets a separate TCP socket and browser close releases it', async t => {
  const connected = [], closed = []
  const { url } = await fixtures(t, peer => {
    connected.push(peer)
    peer.write(encodeFrame('{"type":"HELLO","payload":{}}'))
    peer.on('close', () => closed.push(peer))
  })
  for (let i = 0; i < 2; ++i) {
    const client = new WebSocket(url, { origin: 'http://chatapp.test' })
    const next = inbox(client)
    await once(client, 'open')
    await next('HELLO')
    const socketClosed = once(connected[i], 'close')
    client.close()
    await socketClosed
  }
  assert.equal(connected.length, 2)
  assert.equal(closed.length, 2)
})

test('cross-origin WebSocket requests are rejected before opening TCP', async t => {
  let connections = 0
  const { url } = await fixtures(t, () => ++connections)
  const client = new WebSocket(url, { origin: 'https://untrusted.example' })
  client.on('error', () => {})
  const response = new Promise(resolve => client.on('unexpected-response', (_request, response) => {
    resolve(response.statusCode)
    response.resume()
    client.terminate()
  }))
  assert.equal(await response, 403)
  assert.equal(connections, 0)
})

test('an invalid upstream frame produces a bounded error and closes the browser connection', async t => {
  const { url } = await fixtures(t, peer => peer.write(Buffer.from([0, 1, 0, 1])))
  const client = new WebSocket(url, { origin: 'http://chatapp.test' })
  const next = inbox(client)
  t.after(() => client.terminate())
  await once(client, 'open')
  assert.equal((await next('BRIDGE_ERROR')).payload.code, 'INVALID_SERVER_FRAME')
})
