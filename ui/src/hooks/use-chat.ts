import { useEffect, useMemo, useRef, useState } from 'react'
import { ChatConnection, friendlyError, type HistoryPage, type LoginResult, type User } from '@/lib/connection'

export type MessagePreview = { history_id: string; sender_id: string; text: string }
export type Person = User & { online: boolean; friend: boolean; lastMessageId?: string; lastMessage?: MessagePreview | null; readThrough?: string }
export type Note = { id: string; historyId?: string; text: string; time: string; status: 'sending' | 'sent' | 'failed'; mine?: boolean }
export type FriendRequest = { friend_request_id: string; from_user: User; to_user: User }
type SearchResult = { user: User | null; relationship: 'self' | 'friend' | 'incoming' | 'outgoing' | 'none'; friend_request_id?: string | null }
type HistoryState = { loaded: boolean; loading: boolean; before: string | null; failed: boolean }

function latestMessageId(previous = '0', next = '0') {
  return BigInt(previous) > BigInt(next) ? previous : next
}

export function useChat() {
  const connection = useMemo(() => new ChatConnection(), [])
  const [user, setUser] = useState<User | null>(null)
  const [people, setPeople] = useState<Record<string, Person>>({})
  const [notes, setNotes] = useState<Note[]>([])
  const [error, setError] = useState('')
  const [notice, setNotice] = useState('')
  const [loggingIn, setLoggingIn] = useState(false)
  const [loggingOut, setLoggingOut] = useState(false)
  const [refreshing, setRefreshing] = useState(false)
  const [friendBusy, setFriendBusy] = useState(false)
  const friendLock = useRef(false)
  const leaving = useRef(false)
  const identity = useRef<User | null>(null)
  const [incoming, setIncoming] = useState<FriendRequest[]>([])
  const [outgoing, setOutgoing] = useState<FriendRequest[]>([])
  const [searchResult, setSearchResult] = useState<SearchResult | null>(null)
  const [searching, setSearching] = useState(false)
  const searchSequence = useRef(0)
  const [messages, setMessages] = useState<Record<string, Note[]>>({})
  const [history, setHistory] = useState<Record<string, HistoryState>>({})
  const historyState = useRef<Record<string, HistoryState>>({})
  const readCursors = useRef<Record<string, string>>({})
  const markingRead = useRef(new Map<string, { wanted: string }>())

  function clearSearch() { searchSequence.current++; setSearchResult(null); setSearching(false) }
  function clearSession() {
    identity.current = null
    setPeople({}); setNotes([]); setIncoming([]); setOutgoing([]); setMessages({}); setNotice('')
    historyState.current = {}; setHistory({}); clearSearch()
    readCursors.current = {}; markingRead.current.clear()
  }
  function applyRead(peerId: string, through: string) {
    readCursors.current[peerId] = latestMessageId(readCursors.current[peerId], through)
    setPeople(current => current[peerId] ? { ...current, [peerId]: { ...current[peerId],
      readThrough: latestMessageId(current[peerId].readThrough, through) } } : current)
  }
  function friendChanged(accepted: boolean, payload: Record<string, unknown>) {
    const id = String(payload.friend_request_id)
    setIncoming(current => current.filter(request => request.friend_request_id !== id))
    setOutgoing(current => current.filter(request => request.friend_request_id !== id))
    const peer = (payload.users as User[]).find(person => person.user_id !== identity.current?.user_id)
    if (!peer || !identity.current) return
    if (accepted) setPeople(current => ({ ...current, [peer.user_id]: { ...current[peer.user_id], ...peer, online: current[peer.user_id]?.online ?? false, friend: true } }))
    setSearchResult(current => current?.user?.user_id === peer.user_id ? { user: peer, relationship: accepted ? 'friend' : 'none' } : current)
    setNotice(accepted ? `Bạn và ${peer.username} đã trở thành bạn bè.` : 'Yêu cầu kết bạn đã được từ chối.')
  }

  useEffect(() => {
    const unsubscribe = connection.subscribe(message => {
      if (message.type === 'USER_ONLINE') {
        const person = message.payload.user as User
        setPeople(current => ({ ...current, [person.user_id]: { ...current[person.user_id], ...person, online: true, friend: current[person.user_id]?.friend ?? false } }))
      } else if (message.type === 'USER_OFFLINE') {
        const id = String(message.payload.user_id)
        setPeople(current => current[id] ? { ...current, [id]: { ...current[id], online: false } } : current)
      } else if (message.type === 'FRIEND_REQUESTED') {
        const request = message.payload as unknown as FriendRequest
        setIncoming(current => current.some(item => item.friend_request_id === request.friend_request_id) ? current : [...current, request])
        setSearchResult(current => current?.user?.user_id === request.from_user.user_id ? { ...current, relationship: 'incoming', friend_request_id: request.friend_request_id } : current)
      } else if (message.type === 'FRIEND_ACCEPTED' || message.type === 'FRIEND_REJECTED') {
        friendChanged(message.type === 'FRIEND_ACCEPTED', message.payload)
      } else if (message.type === 'PRIVATE_MESSAGE') {
        const sender = message.payload.sender as User
        const recipient = message.payload.recipient as User
        if (!identity.current) return
        const mine = sender.user_id === identity.current.user_id
        const peer = mine ? recipient : sender
        const historyId = String(message.payload.history_id)
        const text = String(message.payload.text)
        const note: Note = { id: String(message.payload.message_id), historyId, text, time: String(message.payload.sent_at), status: 'sent', mine }
        setPeople(current => {
          const previous = current[peer.user_id]
          return { ...current, [peer.user_id]: { ...previous, ...peer, friend: true, online: previous?.online ?? false,
            lastMessageId: latestMessageId(previous?.lastMessageId, historyId),
            lastMessage: BigInt(historyId) >= BigInt(previous?.lastMessageId ?? '0')
              ? { history_id: historyId, sender_id: sender.user_id, text: Array.from(text).slice(0, 120).join('') } : previous?.lastMessage } }
        })
        setMessages(current => {
          const previous = current[peer.user_id] ?? []
          return previous.some(item => item.id === note.id) ? current : { ...current, [peer.user_id]: [...previous, note] }
        })
      } else if (message.type === 'CHAT_READ') {
        applyRead(String(message.payload.peer_user_id), String(message.payload.read_through))
      } else if (message.type === 'BRIDGE_ERROR') {
        if (!leaving.current) setError(friendlyError(String(message.payload.code)))
      } else if (message.type === 'DISCONNECTED') {
        if (identity.current && !leaving.current) setError('Bạn đã mất kết nối. Đăng nhập lại để tiếp tục nhé.')
        setUser(null); clearSession()
      }
    })
    return () => { unsubscribe(); connection.close() }
  }, [connection])

  async function refreshFriends(account: User) {
    let after: string | null = null
    do {
      const page: { users: User[]; last_message_ids?: Record<string, string>;
        conversations?: Record<string, { last_message: MessagePreview | null; read_through: string }>;
        next_after_user_id: string | null } = await connection.request('FRIEND_LIST', after ? { after_user_id: after } : {})
      if (identity.current !== account) return
      for (const person of page.users) readCursors.current[person.user_id] = latestMessageId(readCursors.current[person.user_id], page.conversations?.[person.user_id]?.read_through)
      setPeople(current => {
        const updated = { ...current }
        for (const person of page.users) {
          const previous = current[person.user_id], summary = page.conversations?.[person.user_id]
          const latest = page.last_message_ids?.[person.user_id]
          updated[person.user_id] = { ...person, online: previous?.online ?? false, friend: true,
            lastMessageId: latestMessageId(previous?.lastMessageId, latest),
            lastMessage: summary && BigInt(latest ?? '0') >= BigInt(previous?.lastMessageId ?? '0') ? summary.last_message : previous?.lastMessage,
            readThrough: latestMessageId(previous?.readThrough, readCursors.current[person.user_id]) }
        }
        return updated
      })
      after = page.next_after_user_id
    } while (after)
    const requests = await connection.request<{ incoming: FriendRequest[]; outgoing: FriendRequest[] }>('FRIEND_REQUESTS')
    if (identity.current === account) { setIncoming(requests.incoming); setOutgoing(requests.outgoing) }
  }

  async function login(username: string, password: string) {
    const passwordBytes = new TextEncoder().encode(password).length
    if (passwordBytes < 8 || passwordBytes > 128) { setError('Mật khẩu chưa đúng định dạng. Vui lòng sử dụng mật khẩu được cấp.'); return }
    setLoggingIn(true); setError(''); leaving.current = false
    try {
      await connection.connect()
      const result = await connection.request<LoginResult>('LOGIN', { username, password })
      clearSession()
      identity.current = result.user
      setPeople(Object.fromEntries(result.online_users.map(person => [person.user_id, { ...person, online: true, friend: false }])))
      setUser(result.user)
      await refreshFriends(result.user)
    } catch (cause) { setError(cause instanceof Error ? cause.message : 'Chưa thể đăng nhập.') }
    finally { setLoggingIn(false) }
  }
  async function logout() {
    leaving.current = true; setLoggingOut(true)
    try { await connection.request('LOGOUT') } catch { /* A closed socket also releases the session. */ }
    connection.close(); setUser(null); clearSession(); setError(''); setLoggingOut(false)
  }
  async function refresh() {
    const account = identity.current
    if (!account) return
    setRefreshing(true); setError('')
    try {
      const result = await connection.request<{ users: User[] }>('ONLINE_LIST')
      if (identity.current !== account) return
      setPeople(current => {
        const updated = Object.fromEntries(Object.entries(current).map(([id, person]) => [id, { ...person, online: false }]))
        for (const person of result.users) updated[person.user_id] = { ...current[person.user_id], ...person, online: true, friend: current[person.user_id]?.friend ?? false }
        return updated
      })
      await refreshFriends(account)
    } catch (cause) { if (identity.current === account) setError(cause instanceof Error ? cause.message : 'Chưa thể cập nhật danh sách.') }
    finally { setRefreshing(false) }
  }
  async function searchUser(username: string) {
    const account = identity.current, sequence = ++searchSequence.current
    if (!account) return
    setSearching(true); setSearchResult(null); setError('')
    try {
      const result = await connection.request<SearchResult>('USER_SEARCH', { username: username.trim() })
      if (identity.current === account && sequence === searchSequence.current) setSearchResult(result)
    } catch (cause) { if (identity.current === account && sequence === searchSequence.current) setError(cause instanceof Error ? cause.message : 'Chưa tìm được người dùng.') }
    finally { if (sequence === searchSequence.current) setSearching(false) }
  }
  async function friendAction(work: () => Promise<void>) {
    if (friendLock.current) return
    const account = identity.current
    friendLock.current = true; setFriendBusy(true); setError('')
    try { await work() }
    catch (cause) { if (identity.current === account && !leaving.current) setError(cause instanceof Error ? cause.message : 'Chưa xử lý được yêu cầu kết bạn.') }
    finally { friendLock.current = false; setFriendBusy(false) }
  }
  async function requestFriend(peer: User) {
    await friendAction(async () => {
      const account = identity.current
      const request = await connection.request<FriendRequest>('FRIEND_REQUEST', { target_user_id: peer.user_id })
      if (identity.current !== account) return
      setOutgoing(current => current.some(item => item.friend_request_id === request.friend_request_id) ? current : [...current, request])
      setSearchResult(current => current?.user?.user_id === peer.user_id ? { user: peer, relationship: 'outgoing', friend_request_id: request.friend_request_id } : current)
      setNotice(`Đã gửi yêu cầu kết bạn tới @${peer.username}.`)
    })
  }
  async function respondToFriend(requestId: string, accept: boolean) {
    await friendAction(async () => { await connection.request('FRIEND_RESPOND', { friend_request_id: requestId, accept }) })
  }
  async function sendNote(text: string) {
    const id = crypto.randomUUID(), time = new Date().toISOString()
    setNotes(current => [...current, { id, text, time, status: 'sending' }])
    try {
      const result = await connection.request<{ text: string }>('ECHO', { text })
      setNotes(current => current.map(note => note.id === id ? { ...note, text: result.text, status: 'sent' } : note))
    } catch { setNotes(current => current.map(note => note.id === id ? { ...note, status: 'failed' } : note)) }
  }
  async function loadHistory(peerId: string, older = false) {
    const account = identity.current, state = historyState.current[peerId]
    if (!account || state?.loading || (!older && state?.loaded) || (older && !state?.before)) return
    const update = (next: HistoryState) => { historyState.current = { ...historyState.current, [peerId]: next }; setHistory(historyState.current) }
    update({ loaded: state?.loaded ?? false, loading: true, before: state?.before ?? null, failed: false })
    try {
      const page = await connection.request<HistoryPage>('CHAT_HISTORY', { peer_user_id: peerId, ...(older && state?.before ? { before: state.before } : {}) })
      if (identity.current !== account) return
      setMessages(current => {
        const previous = current[peerId] ?? [], known = new Set(previous.map(message => message.id))
        const saved: Note[] = page.messages.filter(message => !known.has(message.message_id)).map(message => ({ id: message.message_id, historyId: message.history_id, text: message.text, time: message.sent_at, status: 'sent', mine: message.sender.user_id === account.user_id }))
        return { ...current, [peerId]: [...saved, ...previous] }
      })
      update({ loaded: true, loading: false, before: page.next_before, failed: false })
    } catch (cause) {
      if (identity.current !== account) return
      update({ loaded: state?.loaded ?? false, loading: false, before: state?.before ?? null, failed: true })
      setError(cause instanceof Error ? cause.message : 'Chưa tải được lịch sử trò chuyện.')
    }
  }
  async function sendPrivate(peerId: string, text: string) {
    const account = identity.current
    if (!account || leaving.current) return false
    try { await connection.request('PRIVATE_MESSAGE', { peer_user_id: peerId, text }); return true }
    catch (cause) { if (identity.current === account && !leaving.current) setError(cause instanceof Error ? cause.message : 'Chưa gửi được tin nhắn.'); return false }
  }
  async function markRead(peerId: string, through: string) {
    const account = identity.current
    if (!account || BigInt(through) <= BigInt(readCursors.current[peerId] ?? '0')) return
    const existing = markingRead.current.get(peerId)
    if (existing) { existing.wanted = latestMessageId(existing.wanted, through); return }
    const job = { wanted: through }
    markingRead.current.set(peerId, job)
    try {
      while (identity.current === account && BigInt(job.wanted) > BigInt(readCursors.current[peerId] ?? '0')) {
        const result = await connection.request<{ read_through: string }>('CHAT_MARK_READ', { peer_user_id: peerId, history_id: job.wanted })
        if (identity.current !== account) return
        applyRead(peerId, result.read_through)
      }
    } catch (cause) {
      if (identity.current === account && !leaving.current) setError(cause instanceof Error ? cause.message : 'Chưa lưu được trạng thái đã đọc.')
    } finally { if (markingRead.current.get(peerId) === job) markingRead.current.delete(peerId) }
  }

  return { user, people: Object.values(people).sort((a, b) => {
    const first = BigInt(a.lastMessageId ?? '0'), second = BigInt(b.lastMessageId ?? '0')
    return first === second ? a.username.localeCompare(b.username) : first > second ? -1 : 1
  }), notes, messages, history,
    error, notice, loggingIn, loggingOut, refreshing, friendBusy, incoming, outgoing, searchResult, searching,
    login, logout, refresh, searchUser, clearSearch, requestFriend, respondToFriend, sendNote, sendPrivate, loadHistory, markRead,
    clearError: () => setError(''), clearNotice: () => setNotice('') }
}
