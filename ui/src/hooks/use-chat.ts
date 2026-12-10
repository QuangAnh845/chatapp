import { useEffect, useMemo, useRef, useState } from 'react'
import { ChatConnection, friendlyError, type HistoryPage, type LoginResult, type User } from '@/lib/connection'
import { loadConversationContacts, rememberConversationContact } from '@/lib/conversation-contacts'

export type Person = User & { online: boolean }
export type Note = { id: string; text: string; time: string; status: 'sending' | 'sent' | 'failed'; mine?: boolean; system?: boolean }
type Invitation = { id: string; peer: User; incoming: boolean; expiresAt: string }
type ActiveChat = { id: string; peer: User }
type HistoryState = { loaded: boolean; loading: boolean; before: string | null; failed: boolean }

export function useChat() {
  const connection = useMemo(() => new ChatConnection(), [])
  const [user, setUser] = useState<User | null>(null)
  const [people, setPeople] = useState<Record<string, Person>>({})
  const [notes, setNotes] = useState<Note[]>([])
  const [error, setError] = useState('')
  const [loggingIn, setLoggingIn] = useState(false)
  const [loggingOut, setLoggingOut] = useState(false)
  const [refreshing, setRefreshing] = useState(false)
  const leaving = useRef(false)
  const signedIn = useRef(false)
  const identity = useRef<User | null>(null)
  const activeRef = useRef<ActiveChat | null>(null)
  const invitationRef = useRef<Invitation | null>(null)
  const conversations = useRef(new Map<string, User>())
  const [activeChat, setActiveChat] = useState<ActiveChat | null>(null)
  const [invitation, setInvitation] = useState<Invitation | null>(null)
  const [messages, setMessages] = useState<Record<string, Note[]>>({})
  const [notice, setNotice] = useState('')
  const [chatBusy, setChatBusy] = useState(false)
  const busyRef = useRef(false)
  const [history, setHistory] = useState<Record<string, HistoryState>>({})
  const historyState = useRef<Record<string, HistoryState>>({})

  function clearPrivate() {
    activeRef.current = null
    invitationRef.current = null
    conversations.current.clear()
    identity.current = null
    setActiveChat(null)
    setInvitation(null)
    setMessages({})
    setNotice('')
    historyState.current = {}
    setHistory({})
  }

  function addSystem(peer: User, text: string, id: string) {
    setMessages(current => ({ ...current, [peer.user_id]: [...(current[peer.user_id] ?? []),
      { id, text, time: new Date().toISOString(), status: 'sent', system: true }] }))
  }

  useEffect(() => {
    const unsubscribe = connection.subscribe(message => {
      if (message.type === 'USER_ONLINE') {
        const person = message.payload.user as User
        setPeople(current => ({ ...current, [person.user_id]: { ...person, online: true } }))
      } else if (message.type === 'USER_OFFLINE') {
        const id = String(message.payload.user_id)
        setPeople(current => current[id] ? { ...current, [id]: { ...current[id], online: false } } : current)
      } else if (message.type === 'CHAT_REQUESTED') {
        const peer = message.payload.from_user as User
        const next = { id: String(message.payload.chat_request_id), peer, incoming: true,
          expiresAt: String(message.payload.expires_at) }
        invitationRef.current = next
        setInvitation(next)
        setPeople(current => ({ ...current, [peer.user_id]: { ...peer, online: true } }))
        setNotice('')
      } else if (message.type === 'CHAT_STARTED') {
        const users = message.payload.users as User[]
        const peer = users.find(person => person.user_id !== identity.current?.user_id)
        if (!peer || !identity.current) return
        rememberConversationContact(identity.current.user_id, peer)
        setPeople(current => ({ ...current, [peer.user_id]: { ...peer, online: true } }))
        const next = { id: String(message.payload.conversation_id), peer }
        conversations.current.set(next.id, peer)
        activeRef.current = next
        invitationRef.current = null
        setActiveChat(next)
        setInvitation(null)
        setNotice('')
        setError('')
        addSystem(peer, 'Cuộc trò chuyện đã bắt đầu.', message.event_id ?? crypto.randomUUID())
      } else if (message.type === 'PRIVATE_MESSAGE') {
        const peer = conversations.current.get(String(message.payload.conversation_id))
        if (!peer) return
        const sender = message.payload.sender as User
        const note: Note = { id: String(message.payload.message_id), text: String(message.payload.text),
          time: String(message.payload.sent_at), status: 'sent', mine: sender.user_id === identity.current?.user_id }
        setMessages(current => {
          const previous = current[peer.user_id] ?? []
          return previous.some(item => item.id === note.id) ? current : { ...current, [peer.user_id]: [...previous, note] }
        })
      } else if (message.type === 'CHAT_ENDED') {
        const id = String(message.payload.conversation_id)
        const peer = conversations.current.get(id)
        if (!peer) return
        const name = peer.username.charAt(0).toUpperCase() + peer.username.slice(1)
        const reason = String(message.payload.reason)
        const text = reason === 'user_ended'
          ? message.payload.ended_by === identity.current?.user_id ? 'Bạn đã kết thúc cuộc trò chuyện.' : `${name} đã kết thúc cuộc trò chuyện.`
          : reason === 'logout' ? `${name} đã đăng xuất. Cuộc trò chuyện kết thúc.` : `${name} đã mất kết nối. Cuộc trò chuyện kết thúc.`
        if (activeRef.current?.id === id) { activeRef.current = null; setActiveChat(null) }
        addSystem(peer, text, message.event_id ?? crypto.randomUUID())
        setNotice(text)
      } else if (message.type === 'CHAT_REQUEST_CLOSED') {
        const current = invitationRef.current
        if (!current || current.id !== message.payload.chat_request_id) return
        const name = current.peer.username.charAt(0).toUpperCase() + current.peer.username.slice(1)
        const reason = String(message.payload.reason)
        const text = reason === 'expired' ? 'Lời mời đã hết hạn. Bạn có thể mời lại.'
          : reason === 'rejected' ? current.incoming ? 'Bạn đã từ chối lời mời.' : `${name} đã từ chối lời mời.`
          : reason === 'cancelled' ? current.incoming ? `${name} đã hủy lời mời.` : 'Bạn đã hủy lời mời.'
          : `${name} đã ngắt kết nối. Lời mời đã đóng.`
        invitationRef.current = null
        setInvitation(null)
        setNotice(text)
      } else if (message.type === 'BRIDGE_ERROR') {
        if (!leaving.current) setError(friendlyError(String(message.payload.code)))
      } else if (message.type === 'DISCONNECTED') {
        if (signedIn.current && !leaving.current) setError('Bạn đã mất kết nối. Đăng nhập lại để tiếp tục nhé.')
        signedIn.current = false
        setUser(null)
        setPeople({})
        setNotes([])
        clearPrivate()
      }
    })
    return () => { unsubscribe(); connection.close() }
  }, [connection])

  async function login(username: string, password: string) {
    const passwordBytes = new TextEncoder().encode(password).length
    if (passwordBytes < 8 || passwordBytes > 128) {
      setError('Mật khẩu chưa đúng định dạng. Vui lòng sử dụng mật khẩu được cấp.')
      return
    }
    setLoggingIn(true)
    setError('')
    leaving.current = false
    try {
      await connection.connect()
      const result = await connection.request<LoginResult>('LOGIN', { username, password })
      setPeople(Object.fromEntries([
        ...loadConversationContacts(result.user.user_id).map(person => [person.user_id, { ...person, online: false }] as const),
        ...result.online_users.map(person => [person.user_id, { ...person, online: true }] as const),
      ]))
      setNotes([])
      clearPrivate()
      identity.current = result.user
      signedIn.current = true
      setUser(result.user)
      // Saved messages also make the contact available on another browser.
      let after: string | null = null
      do {
        const page: { users: User[]; next_after_user_id: string | null } = await connection.request('CHAT_LIST', after ? { after_user_id: after } : {})
        if (identity.current !== result.user) return
        setPeople(current => {
          const updated = { ...current }
          for (const person of page.users) updated[person.user_id] = current[person.user_id] ?? { ...person, online: false }
          return updated
        })
        after = page.next_after_user_id
      } while (after)
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : 'Chưa thể đăng nhập.')
    } finally {
      setLoggingIn(false)
    }
  }

  async function logout() {
    leaving.current = true
    setLoggingOut(true)
    try { await connection.request('LOGOUT') } catch { /* Closing locally also releases the server session. */ }
    connection.close()
    signedIn.current = false
    setUser(null)
    setPeople({})
    setNotes([])
    clearPrivate()
    setError('')
    setLoggingOut(false)
  }

  async function refresh() {
    setRefreshing(true)
    setError('')
    try {
      const result = await connection.request<{ users: User[] }>('ONLINE_LIST')
      setPeople(current => {
        const updated = Object.fromEntries(Object.entries(current).map(([id, person]) => [id, { ...person, online: false }]))
        for (const person of result.users) updated[person.user_id] = { ...person, online: true }
        return updated
      })
    } catch (cause) { setError(cause instanceof Error ? cause.message : 'Chưa thể cập nhật danh sách.') }
    finally { setRefreshing(false) }
  }

  async function sendNote(text: string) {
    const id = crypto.randomUUID()
    const time = new Date().toISOString()
    setNotes(current => [...current, { id, text, time, status: 'sending' }])
    try {
      const result = await connection.request<{ text: string }>('ECHO', { text })
      setNotes(current => current.map(note => note.id === id ? { ...note, text: result.text, status: 'sent' } : note))
    } catch {
      setNotes(current => current.map(note => note.id === id ? { ...note, status: 'failed' } : note))
    }
  }

  async function loadHistory(peerId: string, older = false) {
    const account = identity.current
    const state = historyState.current[peerId]
    if (!account || state?.loading || (!older && state?.loaded) || (older && !state?.before)) return
    const update = (next: HistoryState) => {
      historyState.current = { ...historyState.current, [peerId]: next }
      setHistory(historyState.current)
    }
    update({ loaded: state?.loaded ?? false, loading: true, before: state?.before ?? null, failed: false })
    try {
      const page = await connection.request<HistoryPage>('CHAT_HISTORY', {
        peer_user_id: peerId, ...(older && state?.before ? { before: state.before } : {}),
      })
      if (identity.current !== account) return
      setMessages(current => {
        const previous = current[peerId] ?? []
        const known = new Set(previous.map(message => message.id))
        const saved: Note[] = page.messages.filter(message => !known.has(message.message_id)).map(message => ({
          id: message.message_id, text: message.text, time: message.sent_at, status: 'sent', mine: message.sender.user_id === account.user_id,
        }))
        return { ...current, [peerId]: [...saved, ...previous] }
      })
      update({ loaded: true, loading: false, before: page.next_before, failed: false })
    } catch (cause) {
      if (identity.current !== account) return
      update({ loaded: state?.loaded ?? false, loading: false, before: state?.before ?? null, failed: true })
      setError(cause instanceof Error ? cause.message : 'Chưa tải được lịch sử trò chuyện.')
    }
  }

  async function performChat(work: () => Promise<void>) {
    if (busyRef.current) return
    busyRef.current = true
    setChatBusy(true)
    setError('')
    setNotice('')
    try { await work() }
    catch (cause) { if (!leaving.current) setError(cause instanceof Error ? cause.message : 'Chưa thể xử lý cuộc trò chuyện.') }
    finally { busyRef.current = false; setChatBusy(false) }
  }

  async function endCurrent() {
    const active = activeRef.current
    const pending = invitationRef.current
    if (active) await connection.request('CHAT_END', { conversation_id: active.id })
    else if (pending) await connection.request(pending.incoming ? 'CHAT_REJECT' : 'CHAT_END', { chat_request_id: pending.id })
  }

  async function requestChat(peer: User) {
    await performChat(async () => {
      if (activeRef.current?.peer.user_id === peer.user_id || invitationRef.current?.peer.user_id === peer.user_id) return
      await endCurrent()
      const result = await connection.request<{ chat_request_id: string; expires_at: string }>('CHAT_REQUEST', { target_user_id: peer.user_id })
      const next = { id: result.chat_request_id, peer, incoming: false, expiresAt: result.expires_at }
      invitationRef.current = next
      setInvitation(next)
    })
  }

  async function respondToInvitation(accept: boolean) {
    await performChat(async () => {
      const pending = invitationRef.current
      if (!pending?.incoming) return
      await connection.request(accept ? 'CHAT_ACCEPT' : 'CHAT_REJECT', { chat_request_id: pending.id })
    })
  }

  async function sendPrivate(text: string) {
    const active = activeRef.current
    if (!active || busyRef.current) return false
    try {
      await connection.request('PRIVATE_MESSAGE', { conversation_id: active.id, text })
      return true
    } catch (cause) {
      if (!leaving.current) setError(cause instanceof Error ? cause.message : 'Chưa gửi được tin nhắn.')
      return false
    }
  }

  return { user, people: Object.values(people).sort((a, b) => a.username.localeCompare(b.username)),
    notes, error, loggingIn, loggingOut, refreshing, login, logout, refresh, sendNote,
    activeChat, invitation, messages, notice, chatBusy, requestChat, respondToInvitation,
    history, loadHistory,
    endChat: () => performChat(endCurrent), sendPrivate,
    clearError: () => setError(''), clearNotice: () => setNotice('') }
}
