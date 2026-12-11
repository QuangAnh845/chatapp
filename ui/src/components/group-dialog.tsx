import { useEffect, useRef, useState, type FormEvent } from 'react'
import { LogOut, UsersRound, X } from 'lucide-react'
import { GlassButton } from './liquid-glass/glass-button'
import { GlassIconButton } from './glass-icon-button'
import type { useChat } from '@/hooks/use-chat'
import type { Group } from '@/hooks/use-groups'

type Chat = ReturnType<typeof useChat>
const displayName = (name: string) => name.charAt(0).toUpperCase() + name.slice(1)

export function CreateGroupDialog({ chat, onClose, onCreated }: { chat: Chat; onClose: () => void; onCreated: (group: Group) => void }) {
  const dialog = useRef<HTMLDialogElement>(null)
  const [name, setName] = useState('')
  const bytes = new TextEncoder().encode(name.trim()).length
  useEffect(() => { dialog.current?.showModal() }, [])
  async function submit(event: FormEvent) {
    event.preventDefault()
    if (!bytes || bytes > 128) return
    const group = await chat.createGroup(name)
    if (group) onCreated(group)
  }
  return <dialog ref={dialog} className="friends-dialog group-dialog" aria-labelledby="create-group-title" onCancel={onClose} onClick={event => { if (event.target === event.currentTarget) onClose() }}>
    <GlassIconButton className="friends-close" size="sm" label="Đóng tạo nhóm" onClick={onClose} icon={<X />} />
    <span className="group-dialog-symbol"><UsersRound /></span>
    <h2 id="create-group-title">Tạo nhóm chat</h2><p>Một không gian chung cho bạn bè. Tạo nhóm rồi mời mọi người tham gia.</p>
    <form onSubmit={submit} className="group-create-form">
      <label htmlFor="group-name">Tên nhóm</label>
      <input id="group-name" placeholder="Ví dụ: Nhóm học lập trình mạng" value={name} onChange={event => setName(event.target.value)} maxLength={128} autoFocus required disabled={chat.groupBusy} />
      <small className={bytes > 128 ? 'friend-error' : ''}>{bytes}/128 byte · Tối đa 20 thành viên</small>
      {chat.error && <p className="friend-error" role="alert">{chat.error}</p>}
      <GlassButton type="submit" material="tinted" className="bg-blue-600 text-white" disabled={!bytes || bytes > 128 || chat.groupBusy}>{chat.groupBusy ? 'Đang tạo…' : 'Tạo nhóm'}</GlassButton>
    </form>
  </dialog>
}

export function GroupDialog({ chat, group, onClose, onLeft }: { chat: Chat; group: Group; onClose: () => void; onLeft: () => void }) {
  const dialog = useRef<HTMLDialogElement>(null)
  const [query, setQuery] = useState('')
  const [confirmLeave, setConfirmLeave] = useState(false)
  const details = chat.groupDetails[group.group_id]
  const memberIds = new Set(details?.members.map(item => item.user_id))
  const invitedIds = new Set(details?.invites.map(item => item.target_user.user_id))
  const friends = chat.people.filter(person => person.friend && !memberIds.has(person.user_id) && person.username.toLowerCase().includes(query.replace(/^@/, '').toLowerCase()))
  useEffect(() => { dialog.current?.showModal(); void chat.loadGroupMembers(group.group_id) }, [group.group_id])
  async function leave() { if (await chat.leaveGroup(group.group_id)) onLeft() }
  return <dialog ref={dialog} className="friends-dialog group-dialog" aria-labelledby="group-details-title" onCancel={onClose} onClick={event => { if (event.target === event.currentTarget) onClose() }}>
    <GlassIconButton className="friends-close" size="sm" label="Đóng thông tin nhóm" onClick={onClose} icon={<X />} />
    <span className="group-dialog-symbol"><UsersRound /></span><h2 id="group-details-title">{group.name}</h2>
    <p>{group.member_count}/20 thành viên · Tin nhắn được lưu kể cả khi bạn offline.</p>
    {chat.error && <p className="friend-error" role="alert">{chat.error}</p>}
    <h3>Thành viên</h3>
    {!details ? <div className="group-loading"><p>Đang tải thành viên…</p>{chat.error && <GlassButton size="sm" onClick={() => void chat.loadGroupMembers(group.group_id)}>Tải lại</GlassButton>}</div> : <>
      <div className="group-member-list" aria-label="Thành viên nhóm">{details.members.map(person => {
        const online = person.user_id === chat.user?.user_id || chat.people.some(item => item.user_id === person.user_id && item.online)
        return <section className="friend-result" key={person.user_id}>
          <span className="avatar small blue" aria-label={online ? 'Đang online' : 'Offline'}>{person.username.charAt(0).toUpperCase()}<span className={`online-dot ${online ? '' : 'offline'}`} /></span>
          <div><strong>{displayName(person.username)}{person.user_id === chat.user?.user_id ? ' (Bạn)' : ''}</strong><small>@{person.username}</small></div>
          {person.user_id === group.owner_id && <span className="group-owner">Trưởng nhóm</span>}
        </section>
      })}</div>
      <h3>Mời bạn bè</h3><p className="group-helper">Bạn bè có thể nhận và chấp nhận lời mời khi online trở lại.</p>
      <input className="group-friend-search" aria-label="Tìm bạn để mời vào nhóm" placeholder="Tìm trong bạn bè…" value={query} onChange={event => setQuery(event.target.value)} />
      <div className="group-invite-list" aria-label="Bạn bè có thể mời">{friends.map(person => <section className="friend-result" key={person.user_id}><span className="avatar small mint">{person.username.charAt(0).toUpperCase()}</span><div><strong>{displayName(person.username)}</strong><small>@{person.username}</small></div>
        {invitedIds.has(person.user_id) ? <span>Đã mời</span> : <GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.groupBusy || group.member_count >= 20} onClick={() => void chat.inviteToGroup(group.group_id, person)}>Mời</GlassButton>}
      </section>)}{friends.length === 0 && <p className="friend-empty">{query ? 'Không có bạn bè phù hợp.' : 'Bạn bè của bạn đều đã ở trong nhóm hoặc bạn chưa kết bạn với ai.'}</p>}</div>
      {details.invites.length > 0 && <p className="group-helper" aria-label="Lời mời nhóm đang chờ">Đang chờ: {details.invites.map(item => `@${item.target_user.username}`).join(', ')}</p>}
    </>}
    <div className="group-leave-section">
      {confirmLeave ? <><p>{group.member_count === 1 ? 'Bạn là thành viên cuối cùng. Rời nhóm sẽ xóa nhóm và toàn bộ lịch sử tin nhắn của nhóm.' : group.owner_id === chat.user?.user_id ? 'Quyền trưởng nhóm sẽ chuyển cho thành viên tham gia sớm nhất còn lại. Bạn sẽ không xem được tin nhắn sau khi rời nhóm.' : 'Sau khi rời nhóm, bạn sẽ không xem được lịch sử hoặc nhận tin nhắn mới của nhóm.'}</p>
        <div className="friend-request-actions"><GlassButton size="sm" onClick={() => setConfirmLeave(false)} disabled={chat.groupBusy}>Ở lại</GlassButton><GlassButton size="sm" material="tinted" className="bg-rose-50 text-rose-600" disabled={chat.groupBusy} onClick={() => void leave()}>Xác nhận rời nhóm</GlassButton></div></>
        : <GlassButton size="sm" material="tinted" className="bg-rose-50 text-rose-600" icon={<LogOut />} onClick={() => setConfirmLeave(true)}>Rời nhóm</GlassButton>}
    </div>
  </dialog>
}
