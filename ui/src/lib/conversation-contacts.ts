import type { User } from './connection'

const storageKey = (userId: string) => `chatapp:conversation-contacts:v1:${encodeURIComponent(userId)}`

export function loadConversationContacts(userId: string): User[] {
  try {
    const saved: unknown = JSON.parse(localStorage.getItem(storageKey(userId)) ?? '[]')
    if (!Array.isArray(saved)) return []
    const contacts = new Map<string, User>()
    for (const value of saved) {
      if (!value || typeof value !== 'object') continue
      const { user_id, username } = value as Partial<User>
      if (typeof user_id === 'string' && user_id && user_id !== userId && typeof username === 'string' && username) {
        contacts.set(user_id, { user_id, username })
      }
    }
    return [...contacts.values()]
  } catch {
    // Chat still works when browser storage is unavailable or has invalid data.
    return []
  }
}

export function rememberConversationContact(userId: string, peer: User) {
  const contacts = new Map(loadConversationContacts(userId).map(person => [person.user_id, person]))
  contacts.set(peer.user_id, { user_id: peer.user_id, username: peer.username })
  try { localStorage.setItem(storageKey(userId), JSON.stringify([...contacts.values()])) }
  catch { /* Keep the current session usable if browser storage is full or disabled. */ }
}
