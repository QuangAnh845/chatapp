import { useEffect, useRef, useState, type RefObject } from 'react'
import { ChatConnection, type User } from '@/lib/connection'
import type { Note } from './use-chat'

export type GroupInfo = { group_id: string; name: string; owner_id: string; member_count: number }
export type Group = GroupInfo & { activity_id: string; read_through: string;
  last_message: { history_id: string; sender: User; text: string } | null }
export type GroupInvite = { invite_id: string; group: GroupInfo; invited_by: User }
type Member = User & { join_order: string }
type Details = { group: GroupInfo; members: Member[]; invites: { invite_id: string; target_user: User; invited_by: User }[] }
type HistoryState = { loaded: boolean; loading: boolean; before: string | null; failed: boolean }
type Stored = { message_id: string; history_id: string; sender: User; text: string; sent_at: string }
const max = (a = '0', b = '0') => BigInt(a) > BigInt(b) ? a : b

export function useGroups(connection: ChatConnection, identity: RefObject<User | null>,
  setError: (message: string) => void, setNotice: (message: string) => void) {
  const [groups, setGroups] = useState<Record<string, Group>>({})
  const [groupInvites, setInvites] = useState<GroupInvite[]>([])
  const [groupMessages, setMessages] = useState<Record<string, Note[]>>({})
  const [groupHistory, setHistory] = useState<Record<string, HistoryState>>({})
  const [groupDetails, setDetails] = useState<Record<string, Details>>({})
  const [groupBusy, setBusy] = useState(false)
  const busy = useRef(false)
  const membership = useRef(new Map<string, object>())
  const history = useRef<Record<string, HistoryState>>({})
  const reads = useRef<Record<string, string>>({})
  const marking = useRef(new Map<string, { wanted: string }>())
  const detailsVersion = useRef<Record<string, number>>({})
  function remember(info: GroupInfo, summary?: Group) {
    if (!membership.current.has(info.group_id)) membership.current.set(info.group_id, {})
    setGroups(current => {
      const previous = current[info.group_id]
      const latest = summary && BigInt(summary.activity_id) >= BigInt(previous?.activity_id ?? '0') ? summary : previous
      return { ...current, [info.group_id]: { ...info, activity_id: latest?.activity_id ?? '0',
        last_message: latest?.last_message ?? null, read_through: max(previous?.read_through, summary?.read_through) } }
    })
    reads.current[info.group_id] = max(reads.current[info.group_id], summary?.read_through)
  }
  function remove(id: string) {
    membership.current.delete(id); marking.current.delete(id)
    delete history.current[id]; delete reads.current[id]
    setGroups(current => { const next = { ...current }; delete next[id]; return next })
    setMessages(current => { const next = { ...current }; delete next[id]; return next })
    setHistory(current => { const next = { ...current }; delete next[id]; return next })
    setDetails(current => { const next = { ...current }; delete next[id]; return next })
  }
  function clearGroups() {
    membership.current.clear(); history.current = {}; reads.current = {}; marking.current.clear(); detailsVersion.current = {}
    setGroups({}); setInvites([]); setMessages({}); setHistory({}); setDetails({})
  }
  function applyRead(id: string, through: string) {
    reads.current[id] = max(reads.current[id], through)
    setGroups(current => current[id] ? { ...current, [id]: { ...current[id], read_through: max(current[id].read_through, through) } } : current)
  }
  useEffect(() => connection.subscribe(message => {
    const account = identity.current
    if (!account) return
    const p = message.payload
    if (message.type === 'GROUP_INVITED') {
      const invite = p as unknown as GroupInvite
      setInvites(current => current.some(item => item.invite_id === invite.invite_id) ? current : [...current, invite])
    } else if (message.type === 'GROUP_INVITE_CLOSED') {
      setInvites(current => current.filter(item => item.invite_id !== p.invite_id))
      const id = String(p.group_id)
      detailsVersion.current[id] = (detailsVersion.current[id] ?? 0) + 1
      setDetails(current => current[id] ? { ...current, [id]: { ...current[id], invites: current[id].invites.filter(item => item.invite_id !== p.invite_id) } } : current)
    } else if (message.type === 'GROUP_MEMBER_JOINED' || message.type === 'GROUP_MEMBER_LEFT') {
      const info = p.group as GroupInfo | null, actor = p.user as User, id = info?.group_id ?? String(p.group_id)
      detailsVersion.current[id] = (detailsVersion.current[id] ?? 0) + 1
      if (!info || (message.type === 'GROUP_MEMBER_LEFT' && actor.user_id === account.user_id)) remove(id)
      else {
        remember(info)
        setDetails(current => ({ ...current, [id]: { group: info, members: p.members as Member[], invites: current[id]?.invites ?? [] } }))
      }
      setNotice(`${actor.username} ${message.type === 'GROUP_MEMBER_JOINED' ? 'đã tham gia' : 'đã rời'} nhóm${info ? ` ${info.name}` : ''}.`)
    } else if (message.type === 'GROUP_MESSAGE') {
      const id = String(p.group_id)
      if (!membership.current.has(id)) return
      const sender = p.sender as User, sequence = String(p.history_id), activity = String(p.activity_id), text = String(p.text)
      const note: Note = { id: String(p.message_id), historyId: sequence, sender, text, time: String(p.sent_at), status: 'sent', mine: sender.user_id === account.user_id }
      setGroups(current => current[id] && BigInt(activity) >= BigInt(current[id].activity_id) ? { ...current, [id]: { ...current[id], activity_id: activity,
        last_message: { history_id: sequence, sender, text: Array.from(text).slice(0, 120).join('') } } } : current)
      setMessages(current => (current[id] ?? []).some(item => item.id === note.id) ? current : { ...current, [id]: [...(current[id] ?? []), note] })
    } else if (message.type === 'GROUP_READ') applyRead(String(p.group_id), String(p.read_through))
  }), [connection])

  async function refreshGroups(account: User) {
    const result = await connection.request<{ groups: Group[] }>('GROUP_LIST')
    if (identity.current !== account) return
    for (const group of result.groups) remember(group, group)
    const invites = await connection.request<{ invites: GroupInvite[] }>('GROUP_INVITES')
    if (identity.current === account) setInvites(invites.invites)
  }
  async function action<T>(work: (account: User) => Promise<T>): Promise<T | undefined> {
    const account = identity.current
    if (!account || busy.current) return
    busy.current = true; setBusy(true); setError('')
    try { return await work(account) }
    catch (cause) { if (identity.current === account) setError(cause instanceof Error ? cause.message : 'Chưa xử lý được yêu cầu nhóm.') }
    finally { busy.current = false; setBusy(false) }
  }
  async function createGroup(name: string) {
    return action(async account => {
      const result = await connection.request<{ group: Group }>('GROUP_CREATE', { name: name.trim() })
      if (identity.current !== account) return
      remember(result.group, result.group)
      return result.group
    })
  }
  async function respondToGroup(inviteId: string, accept: boolean) {
    return action(async account => {
      const result = await connection.request<{ group?: Group }>(accept ? 'GROUP_INVITE_ACCEPT' : 'GROUP_INVITE_REJECT', { invite_id: inviteId })
      if (identity.current !== account) return
      setInvites(current => current.filter(item => item.invite_id !== inviteId))
      if (result.group) remember(result.group, result.group)
      return result.group
    })
  }
  async function loadGroupMembers(id: string) {
    const account = identity.current, token = membership.current.get(id), version = detailsVersion.current[id] ?? 0
    if (!account || !token) return
    try {
      const result = await connection.request<Details>('GROUP_MEMBERS', { group_id: id })
      if (identity.current !== account || membership.current.get(id) !== token) return
      if ((detailsVersion.current[id] ?? 0) !== version) { void loadGroupMembers(id); return }
      setDetails(current => ({ ...current, [id]: result }))
    } catch (cause) { if (identity.current === account && membership.current.get(id) === token) setError(cause instanceof Error ? cause.message : 'Chưa tải được thành viên.') }
  }
  async function inviteToGroup(id: string, target: User) {
    return action(async account => {
      await connection.request('GROUP_INVITE', { group_id: id, target_user_id: target.user_id })
      if (identity.current !== account) return
      setNotice(`Đã mời ${target.username} tham gia nhóm.`)
      await loadGroupMembers(id)
    })
  }
  async function leaveGroup(id: string) {
    return action(async account => {
      await connection.request('GROUP_LEAVE', { group_id: id })
      if (identity.current !== account) return false
      remove(id); return true
    })
  }
  async function loadGroupHistory(id: string, older = false) {
    const account = identity.current, token = membership.current.get(id), state = history.current[id]
    if (!account || !token || state?.loading || (!older && state?.loaded) || (older && !state?.before)) return
    const update = (next: HistoryState) => { history.current = { ...history.current, [id]: next }; setHistory(history.current) }
    update({ loaded: state?.loaded ?? false, loading: true, before: state?.before ?? null, failed: false })
    try {
      const page = await connection.request<{ messages: Stored[]; next_before: string | null }>('GROUP_HISTORY', { group_id: id, ...(older ? { before: state?.before } : {}) })
      if (identity.current !== account || membership.current.get(id) !== token) return
      setMessages(current => {
        const previous = current[id] ?? [], known = new Set(previous.map(item => item.id))
        const saved: Note[] = page.messages.filter(item => !known.has(item.message_id)).map(item => ({ id: item.message_id, historyId: item.history_id, sender: item.sender,
          text: item.text, time: item.sent_at, mine: item.sender.user_id === account.user_id, status: 'sent' }))
        return { ...current, [id]: [...saved, ...previous] }
      })
      update({ loaded: true, loading: false, before: page.next_before, failed: false })
    } catch (cause) {
      if (identity.current !== account || membership.current.get(id) !== token) return
      update({ loaded: state?.loaded ?? false, loading: false, before: state?.before ?? null, failed: true })
      setError(cause instanceof Error ? cause.message : 'Chưa tải được tin nhắn nhóm.')
    }
  }
  async function sendGroup(id: string, text: string) {
    const account = identity.current
    if (!account || !membership.current.has(id)) return false
    try { await connection.request('GROUP_MESSAGE', { group_id: id, text }); return identity.current === account }
    catch (cause) { if (identity.current === account) setError(cause instanceof Error ? cause.message : 'Chưa gửi được tin nhắn nhóm.'); return false }
  }
  async function markGroupRead(id: string, through: string) {
    const account = identity.current, token = membership.current.get(id)
    if (!account || !token || BigInt(through) <= BigInt(reads.current[id] ?? '0')) return
    const pending = marking.current.get(id)
    if (pending) { pending.wanted = max(pending.wanted, through); return }
    const job = { wanted: through }; marking.current.set(id, job)
    try {
      while (identity.current === account && membership.current.get(id) === token && BigInt(job.wanted) > BigInt(reads.current[id] ?? '0')) {
        const result = await connection.request<{ read_through: string }>('GROUP_MARK_READ', { group_id: id, history_id: job.wanted })
        if (identity.current !== account || membership.current.get(id) !== token) return
        applyRead(id, result.read_through)
      }
    } catch (cause) { if (identity.current === account && membership.current.get(id) === token) setError(cause instanceof Error ? cause.message : 'Chưa lưu được trạng thái đã đọc.') }
    finally { if (marking.current.get(id) === job) marking.current.delete(id) }
  }
  return { groups: Object.values(groups), groupInvites, groupMessages, groupHistory, groupDetails, groupBusy,
    clearGroups, refreshGroups, createGroup, respondToGroup, loadGroupMembers, inviteToGroup, leaveGroup, loadGroupHistory, sendGroup, markGroupRead }
}
