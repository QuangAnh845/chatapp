export const MAX_PAYLOAD = 65536

export function encodeFrame(payload) {
  const body = Buffer.isBuffer(payload) ? payload : Buffer.from(payload, 'utf8')
  if (!body.length || body.length > MAX_PAYLOAD) throw new RangeError('Invalid frame length')
  const header = Buffer.allocUnsafe(4)
  header.writeUInt32BE(body.length)
  return Buffer.concat([header, body])
}

export class FrameDecoder {
  #buffer = Buffer.alloc(0)
  #expected = 0

  get pending() { return this.#buffer.length > 0 || this.#expected > 0 }

  push(chunk) {
    this.#buffer = Buffer.concat([this.#buffer, chunk])
    const frames = []
    while (true) {
      if (!this.#expected) {
        if (this.#buffer.length < 4) break
        this.#expected = this.#buffer.readUInt32BE(0)
        this.#buffer = this.#buffer.subarray(4)
        if (!this.#expected || this.#expected > MAX_PAYLOAD) throw new RangeError('Invalid frame length')
      }
      if (this.#buffer.length < this.#expected) break
      frames.push(this.#buffer.subarray(0, this.#expected))
      this.#buffer = this.#buffer.subarray(this.#expected)
      this.#expected = 0
    }
    // Detach a tiny tail from a potentially large completed frame.
    this.#buffer = Buffer.from(this.#buffer)
    return frames
  }
}
