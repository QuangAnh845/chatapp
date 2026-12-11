export type User = { user_id: string; username: string }
export type WireMessage = {
  type: string
  request_id?: string | null
  event_id?: string
  payload: Record<string, unknown>
}
export type LoginResult = { user: User; online_users: User[]; groups: unknown[] }
export type StoredMessage = { history_id: string; message_id: string; conversation_id: string; sender: User; text: string; sent_at: string }
export type HistoryPage = { peer: User; messages: StoredMessage[]; next_before: string | null }

const errorMessages: Record<string, string> = {
  INVALID_CREDENTIALS: 'Tên đăng nhập hoặc mật khẩu chưa đúng. Bạn thử lại nhé.',
  ALREADY_ONLINE: 'Tài khoản đang đăng nhập ở một nơi khác. Hãy đăng xuất ở đó trước.',
  ALREADY_AUTHENTICATED: 'Bạn đã đăng nhập trong cửa sổ này.',
  AUTH_IN_PROGRESS: 'Đang kiểm tra tài khoản. Vui lòng đợi một chút.',
  LIMIT_EXCEEDED: 'Đã đạt giới hạn nhóm, thành viên, lời mời hoặc yêu cầu. Vui lòng thử lại sau.',
  UNAUTHENTICATED: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  TCP_UNAVAILABLE: 'Chưa kết nối được máy chủ chat. Hãy kiểm tra máy chủ rồi thử lại.',
  NOT_IMPLEMENTED: 'Tính năng này sẽ có trong phiên bản tiếp theo.',
  INVALID_REQUEST: 'Thông tin gửi lên chưa hợp lệ. Vui lòng kiểm tra lại.',
  INTERNAL_ERROR: 'Chưa thể xử lý yêu cầu lúc này. Vui lòng thử lại.',
  ALREADY_FRIENDS: 'Hai bạn đã là bạn bè. Bạn có thể nhắn tin ngay.',
  ALREADY_REQUESTED: 'Đã có yêu cầu kết bạn giữa hai người. Hãy xem danh sách lời mời.',
  NOT_FRIENDS: 'Hai người cần kết bạn trước khi nhắn riêng hoặc mời vào nhóm.',
  ALREADY_MEMBER: 'Người này đã là thành viên của nhóm.',
  ALREADY_INVITED: 'Người này đã có lời mời tham gia nhóm đang chờ.',
  USER_OFFLINE: 'Người dùng hiện không online. Bạn có thể mời lại khi họ kết nối.',
  SELF_TARGET: 'Bạn có thể dùng Ghi chú của tôi để nhắn cho chính mình.',
  NOT_FOUND: 'Không tìm thấy người dùng, nhóm hoặc lời mời này.',
  REQUEST_EXPIRED: 'Lời mời đã hết hạn. Bạn có thể gửi một lời mời mới.',
  FORBIDDEN: 'Bạn không có quyền xử lý yêu cầu này.',
  INVALID_STATE: 'Trạng thái cuộc trò chuyện đã thay đổi. Vui lòng thử lại.',
}

export function friendlyError(code: string) {
  return errorMessages[code] ?? 'Kết nối bị gián đoạn. Vui lòng thử lại.'
}

type Pending = {
  resolve: (result: unknown) => void
  reject: (error: Error) => void
  timer: ReturnType<typeof setTimeout>
}

export class ChatConnection {
  private socket: WebSocket | null = null
  private ready = false
  private connecting: Promise<void> | null = null
  private sequence = 0
  private pending = new Map<string, Pending>()
  private listeners = new Set<(message: WireMessage) => void>()
  private intentionalClose = false

  subscribe(listener: (message: WireMessage) => void) {
    this.listeners.add(listener)
    return () => { this.listeners.delete(listener) }
  }

  private emit(message: WireMessage) {
    for (const listener of this.listeners) listener(message)
  }

  connect(): Promise<void> {
    if (this.ready && this.socket?.readyState === WebSocket.OPEN) return Promise.resolve()
    if (this.connecting) return this.connecting
    this.intentionalClose = false
    const protocol = location.protocol === 'https:' ? 'wss:' : 'ws:'
    const socket = new WebSocket(`${protocol}//${location.host}/socket`)
    this.socket = socket
    this.connecting = new Promise<void>((resolve, reject) => {
      let welcomed = false
      const timeout = setTimeout(() => {
        reject(new Error(friendlyError('TCP_UNAVAILABLE')))
        socket.close()
      }, 8000)
      socket.onmessage = event => {
        if (this.socket !== socket) return
        let message: WireMessage
        try {
          message = JSON.parse(event.data) as WireMessage
        } catch {
          reject(new Error('Máy chủ trả về dữ liệu không hợp lệ.'))
          socket.close()
          return
        }
        if (message.type === 'HELLO') {
          welcomed = true
          this.ready = true
          clearTimeout(timeout)
          resolve()
        } else if (message.type === 'BRIDGE_ERROR') {
          reject(new Error(friendlyError(String(message.payload.code))))
          this.emit(message)
        } else if (message.request_id && this.pending.has(message.request_id)) {
          const pending = this.pending.get(message.request_id)!
          this.pending.delete(message.request_id)
          clearTimeout(pending.timer)
          if (message.type === 'ERROR') pending.reject(new Error(friendlyError(String(message.payload.code))))
          else pending.resolve(message.payload.result)
        } else {
          this.emit(message)
        }
      }
      socket.onerror = () => reject(new Error(friendlyError('TCP_UNAVAILABLE')))
      socket.onclose = () => {
        clearTimeout(timeout)
        if (this.socket !== socket) return
        this.socket = null
        this.ready = false
        this.connecting = null
        if (!welcomed) reject(new Error(friendlyError('TCP_UNAVAILABLE')))
        for (const pending of this.pending.values()) {
          clearTimeout(pending.timer)
          pending.reject(new Error('Kết nối đã đóng. Vui lòng đăng nhập lại.'))
        }
        this.pending.clear()
        if (!this.intentionalClose) this.emit({ type: 'DISCONNECTED', payload: {} })
      }
    }).finally(() => { this.connecting = null })
    return this.connecting
  }

  request<T>(type: string, payload: Record<string, unknown> = {}): Promise<T> {
    if (!this.ready || this.socket?.readyState !== WebSocket.OPEN) {
      return Promise.reject(new Error('Bạn chưa kết nối tới máy chủ.'))
    }
    const requestId = `ui-${++this.sequence}`
    return new Promise<T>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(requestId)
        reject(new Error('Chờ phản hồi quá lâu. Hãy kết nối lại rồi thử lại.'))
        // An ambiguous state-changing timeout must not retain a hidden server session.
        if (['LOGIN', 'LOGOUT', 'FRIEND_REQUEST', 'FRIEND_RESPOND', 'PRIVATE_MESSAGE', 'GROUP_CREATE', 'GROUP_INVITE', 'GROUP_INVITE_ACCEPT', 'GROUP_INVITE_REJECT', 'GROUP_LEAVE', 'GROUP_MESSAGE'].includes(type)) {
          this.ready = false
          this.socket?.close()
        }
      }, 15000)
      this.pending.set(requestId, { resolve: result => resolve(result as T), reject, timer })
      try {
        this.socket!.send(JSON.stringify({ version: 1, type, request_id: requestId, payload }))
      } catch {
        clearTimeout(timer)
        this.pending.delete(requestId)
        reject(new Error('Chưa gửi được yêu cầu. Vui lòng thử lại.'))
      }
    })
  }

  close() {
    this.intentionalClose = true
    this.ready = false
    this.socket?.close()
  }
}
