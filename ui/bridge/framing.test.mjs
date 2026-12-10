import { test } from 'node:test'
import assert from 'node:assert/strict'
import { FrameDecoder, encodeFrame, MAX_PAYLOAD } from './framing.mjs'

test('every header/body split and coalesced UTF-8 frames', () => {
  const text = JSON.stringify({ text: 'Xin chào 👋' })
  const frame = encodeFrame(text)
  for (let split = 0; split <= frame.length; ++split) {
    const decoder = new FrameDecoder()
    const decoded = [...decoder.push(frame.subarray(0, split)), ...decoder.push(frame.subarray(split))]
    assert.deepEqual(decoded.map(value => value.toString()), [text])
    assert.equal(decoder.pending, false)
  }
  const decoder = new FrameDecoder()
  assert.deepEqual(decoder.push(Buffer.concat([frame, frame])).map(value => value.toString()), [text, text])
})

test('bounded frame lengths and incomplete data', () => {
  assert.throws(() => encodeFrame(''), RangeError)
  assert.throws(() => encodeFrame('a'.repeat(MAX_PAYLOAD + 1)), RangeError)
  for (const value of [0, MAX_PAYLOAD + 1, 0xffffffff]) {
    const header = Buffer.alloc(4)
    header.writeUInt32BE(value)
    assert.throws(() => new FrameDecoder().push(header), RangeError)
  }
  const decoder = new FrameDecoder()
  decoder.push(encodeFrame('incomplete').subarray(0, 6))
  assert.equal(decoder.pending, true)
})
