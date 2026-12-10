import { useEffect, useMemo, useRef, useState } from 'react'
import { ChatConnection, friendlyError, type LoginResult, type User } from '@/lib/connection'

export type Person = User & { online: boolean }
export type Note = { id: string; text: string; time: string; status: 'sending' | 'sent' | 'failed' }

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

  useEffect(() => {
    const unsubscribe = connection.subscribe(message => {
      if (message.type === 'USER_ONLINE') {
        const person = message.payload.user as User
        setPeople(current => ({ ...current, [person.user_id]: { ...person, online: true } }))
      } else if (message.type === 'USER_OFFLINE') {
        const id = String(message.payload.user_id)
        setPeople(current => current[id] ? { ...current, [id]: { ...current[id], online: false } } : current)
      } else if (message.type === 'BRIDGE_ERROR') {
        if (!leaving.current) setError(friendlyError(String(message.payload.code)))
      } else if (message.type === 'DISCONNECTED') {
        if (signedIn.current && !leaving.current) setError('Bạn đã mất kết nối. Đăng nhập lại để tiếp tục nhé.')
        signedIn.current = false
        setUser(null)
        setPeople({})
        setNotes([])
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
      setPeople(Object.fromEntries(result.online_users.map(person => [person.user_id, { ...person, online: true }])))
      setNotes([])
      signedIn.current = true
      setUser(result.user)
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

  return { user, people: Object.values(people).sort((a, b) => a.username.localeCompare(b.username)),
    notes, error, loggingIn, loggingOut, refreshing, login, logout, refresh, sendNote,
    clearError: () => setError('') }
}
