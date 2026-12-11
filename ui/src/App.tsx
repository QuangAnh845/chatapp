import { useEffect, useRef, useState, type FormEvent } from 'react'
import { ArrowLeft, ArrowRight, Check, CheckCheck,
  Eye, EyeOff, Info, LockKeyhole, LogOut, MessageCircle, MessageSquare,
  NotebookPen, Paperclip, PencilLine, RefreshCw, Search, Send, Settings2,
  ShieldCheck, Smile, Sparkles, UsersRound, Wifi, X } from 'lucide-react'
import { GlassButton } from '@/components/liquid-glass/glass-button'
import { GlassTabs } from '@/components/liquid-glass/glass-tabs'
import { GlassIconButton } from '@/components/glass-icon-button'
import type { User } from '@/lib/connection'
import { useChat, type Note } from '@/hooks/use-chat'

type Chat = ReturnType<typeof useChat>
type View = 'all' | 'online' | 'groups'
const displayName = (name: string) => name.charAt(0).toUpperCase() + name.slice(1)
const clock = (time: string) => new Date(time).toLocaleTimeString('vi-VN', { hour: '2-digit', minute: '2-digit' })

function Brand({ compact = false }: { compact?: boolean }) {
  return <a className="brand" href="/" aria-label="Chatapp — trang chủ">
    <span className="brand-mark"><MessageSquare strokeWidth={2.5} /></span>
    {!compact && <span>chatapp<span className="brand-period">.</span></span>}
  </a>
}

function Avatar({ name, size = '', online = false, self = false, presence = false }: {
  name: string; size?: string; online?: boolean; self?: boolean; presence?: boolean
}) {
  const color = ['blue', 'mint', 'peach', 'lilac'][name.charCodeAt(0) % 4]
  return <span className={`avatar ${color} ${size}`} aria-hidden="true">
    {self ? <NotebookPen /> : name.slice(0, 1).toUpperCase()}
    {(online || presence) && <span className={`online-dot ${online ? '' : 'offline'}`} data-status={online ? 'online' : 'offline'} />}
  </span>
}

function Login({ chat }: { chat: Chat }) {
  const [username, setUsername] = useState('')
  const [password, setPassword] = useState('')
  const [visible, setVisible] = useState(false)
  async function submit(event: FormEvent) {
    event.preventDefault()
    const submittedPassword = password
    setPassword('')
    await chat.login(username.trim(), submittedPassword)
  }
  return <div className="login-page">
    <header className="login-topbar"><Brand /><span className="small-caption">Một không gian nhỏ để kết nối</span></header>
    <main className="login-main">
      <section className="login-story">
        <span className="eyebrow"><span /> GẦN NHAU HƠN, MỖI NGÀY</span>
        <h1>Chuyện nhỏ.<br />Kết nối <span>lớn.</span></h1>
        <p>Một lời chào, một ý tưởng, một cuộc trò chuyện.<br />Không gian của bạn và những người bạn muốn kết nối.</p>
        <div className="story-art" aria-hidden="true">
          <div className="orbit orbit-one" /><div className="orbit orbit-two" />
          <div className="art-avatar one">A</div><div className="art-avatar two">B</div>
          <div className="art-note"><span className="art-note-icon"><MessageCircle /></span><span>Mọi kết nối đều bắt đầu<br /><strong>từ một lời chào.</strong></span><span className="art-note-heart">✦</span></div>
          <div className="art-bubble">Xin chào! <span>👋</span></div>
          <span className="art-spark one">✦</span><span className="art-spark two">✧</span>
        </div>
        <div className="story-footer"><span><Wifi /> Kết nối trực tiếp</span><span><ShieldCheck /> Không gian riêng của bạn</span></div>
      </section>
      <section className="login-form-panel" aria-labelledby="login-title">
        <div className="login-card">
          <span className="welcome-icon"><MessageCircle /></span>
          <h2 id="login-title">Chào bạn trở lại <span>👋</span></h2>
          <p>Đăng nhập để bắt đầu kết nối.</p>
          <form onSubmit={submit}>
            <label htmlFor="username">Tên đăng nhập</label>
            <div className="form-input"><span>@</span><input id="username" name="username" autoComplete="username" placeholder="Nhập tên của bạn" value={username} onChange={event => setUsername(event.target.value)} required minLength={3} maxLength={32} pattern="[a-zA-Z0-9_]+" disabled={chat.loggingIn} autoFocus /></div>
            <label htmlFor="password">Mật khẩu</label>
            <div className="form-input"><LockKeyhole /><input id="password" name="password" type={visible ? 'text' : 'password'} autoComplete="current-password" placeholder="Nhập mật khẩu" value={password} onChange={event => setPassword(event.target.value)} required minLength={8} disabled={chat.loggingIn} /><GlassIconButton size="sm" label={visible ? 'Ẩn mật khẩu' : 'Hiện mật khẩu'} active={visible} onClick={() => setVisible(!visible)} icon={visible ? <EyeOff /> : <Eye />} /></div>
            {chat.error && <div className="form-error" role="alert"><Info /><span>{chat.error}</span></div>}
            <GlassButton type="submit" material="tinted" size="lg" className="mt-7 w-full bg-blue-600 text-white" disabled={chat.loggingIn} icon={chat.loggingIn ? <RefreshCw className="animate-spin" /> : <ArrowRight />}>{chat.loggingIn ? 'Đang đăng nhập…' : 'Đăng nhập'}</GlassButton>
          </form>
          <div className="login-help"><Info /><p>Chưa có tài khoản? Sử dụng tài khoản được cấp cho bài tập.</p></div>
          <div className="login-card-bottom"><span className="status-dot" /> Sẵn sàng cho một lời chào mới</div>
        </div>
      </section>
    </main>
    <footer className="login-footer"><span>CHATAPP · KẾT NỐI THEO CÁCH CỦA BẠN</span><span>Được làm từ những cuộc trò chuyện.</span></footer>
  </div>
}

function Message({ note, privateChat = false }: { note: Note; privateChat?: boolean }) {
  return <article className={`message-row ${note.mine === false ? 'received' : ''} ${note.status === 'failed' ? 'failed' : ''}`}>
    <div className="message-bubble">{note.text}</div>
    <div className="message-meta"><time dateTime={note.time} title={new Date(note.time).toLocaleString('vi-VN')}>{privateChat && new Date(note.time).toDateString() !== new Date().toDateString() ? `${new Date(note.time).toLocaleDateString('vi-VN')} · ` : ''}{clock(note.time)}</time>
      {note.mine === false ? null : note.status === 'sending' ? <span>Đang gửi…</span> : note.status === 'failed' ? <span>Chưa gửi được</span> : privateChat ? <Check aria-label="Đã lưu tin nhắn" /> : <CheckCheck aria-label="Đã nhận lại ghi chú" />}
    </div>
  </article>
}

function FriendsDialog({ chat, onClose, onSelect }: { chat: Chat; onClose: () => void; onSelect: (user: User) => void }) {
  const dialog = useRef<HTMLDialogElement>(null)
  const [username, setUsername] = useState('')
  useEffect(() => { dialog.current?.showModal() }, [])
  const result = chat.searchResult
  return <dialog ref={dialog} className="friends-dialog" aria-labelledby="friends-title" onCancel={onClose} onClick={event => { if (event.target === event.currentTarget) onClose() }}>
    <GlassIconButton className="friends-close" size="sm" label="Đóng tìm bạn" onClick={onClose} icon={<X />} />
    <h2 id="friends-title">Tìm bạn mới</h2><p>Tìm chính xác username, ví dụ @bob.</p>
    <form className="friend-search-form" onSubmit={event => { event.preventDefault(); void chat.searchUser(username) }}>
      <input aria-label="Tìm bạn bằng username" placeholder="@bob" value={username} onChange={event => { setUsername(event.target.value); chat.clearSearch() }} autoFocus required maxLength={33} />
      <GlassButton type="submit" size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.searching || !username.trim()}>{chat.searching ? 'Đang tìm…' : 'Tìm kiếm'}</GlassButton>
    </form>
    {chat.error && <p className="friend-error" role="alert">{chat.error}</p>}
    {result && (result.user ? <section className="friend-result" aria-label="Kết quả tìm bạn"><Avatar name={result.user.username} /><div><strong>{displayName(result.user.username)}</strong><small>@{result.user.username}</small></div>
      {result.relationship === 'self' ? <span>Đây là bạn</span> : result.relationship === 'friend' ? <GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" onClick={() => onSelect(result.user!)}>Nhắn tin</GlassButton>
        : result.relationship === 'outgoing' ? <span>Đã gửi yêu cầu</span> : result.relationship === 'incoming' ? <GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.friendBusy} onClick={() => void chat.respondToFriend(result.friend_request_id!, true)}>Chấp nhận</GlassButton>
          : <GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.friendBusy} onClick={() => void chat.requestFriend(result.user!)}>Kết bạn</GlassButton>}
    </section> : <p role="status">Không tìm thấy người dùng này.</p>)}
    <h3>Yêu cầu nhận được <span>{chat.incoming.length}</span></h3>
    {chat.incoming.length === 0 ? <p className="friend-empty">Chưa có yêu cầu kết bạn mới.</p> : chat.incoming.map(request => <section className="friend-result" key={request.friend_request_id}><Avatar name={request.from_user.username} /><div><strong>{displayName(request.from_user.username)}</strong><small>@{request.from_user.username}</small></div><div className="friend-request-actions"><GlassButton size="sm" material="tinted" className="bg-slate-100 text-slate-600" disabled={chat.friendBusy} onClick={() => void chat.respondToFriend(request.friend_request_id, false)}>Từ chối</GlassButton><GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.friendBusy} onClick={() => void chat.respondToFriend(request.friend_request_id, true)}>Chấp nhận kết bạn</GlassButton></div></section>)}
    <h3>Đã gửi <span>{chat.outgoing.length}</span></h3>
    {chat.outgoing.length === 0 ? <p className="friend-empty">Chưa có yêu cầu đang chờ.</p> : chat.outgoing.map(request => <section className="friend-result" key={request.friend_request_id}><Avatar name={request.to_user.username} /><div><strong>{displayName(request.to_user.username)}</strong><small>@{request.to_user.username}</small></div><span>Đang chờ chấp nhận</span></section>)}
  </dialog>
}

function Workspace({ chat }: { chat: Chat & { user: NonNullable<Chat['user']> } }) {
  const [selected, setSelected] = useState('self')
  const [view, setView] = useState<View>('all')
  const [query, setQuery] = useState('')
  const [drafts, setDrafts] = useState<Record<string, string>>({})
  const [sending, setSending] = useState(false)
  const sendingRef = useRef(false)
  const [details, setDetails] = useState(() => window.innerWidth >= 1280)
  const [mobileConversation, setMobileConversation] = useState(false)
  const [emojiOpen, setEmojiOpen] = useState(false)
  const [searchMessages, setSearchMessages] = useState(false)
  const [messageQuery, setMessageQuery] = useState('')
  const [about, setAbout] = useState(false)
  const [friendsOpen, setFriendsOpen] = useState(false)
  const [viewportWidth, setViewportWidth] = useState(window.innerWidth)
  const [pageActive, setPageActive] = useState(() => document.visibilityState === 'visible' && document.hasFocus())
  const [bottomVisible, setBottomVisible] = useState(false)
  const searchInput = useRef<HTMLInputElement>(null)
  const draftInput = useRef<HTMLTextAreaElement>(null)
  const messagesEnd = useRef<HTMLDivElement>(null)
  const historyPanel = useRef<HTMLElement>(null)
  const aboutDialog = useRef<HTMLDialogElement>(null)
  const self = selected === 'self'
  const draft = drafts[selected] ?? ''
  const setDraft = (value: string) => setDrafts(current => ({ ...current, [selected]: value }))
  const person = chat.people.find(item => item.user_id === selected)
  const title = self ? 'Ghi chú của tôi' : displayName(person?.username ?? 'Người dùng')
  const onlineCount = chat.people.filter(item => item.friend && item.online).length
  const people = chat.people.filter(person => person.friend && person.username.toLowerCase().includes(query.replace(/^@/, '').toLowerCase()) && (view !== 'online' || person.online))
  const currentMessages = self ? chat.notes : chat.messages[selected] ?? []
  const notes = currentMessages.filter(note => note.text.toLowerCase().includes(messageQuery.toLowerCase()))
  const canWrite = self || Boolean(person?.friend)
  const byteCount = new TextEncoder().encode(draft).length
  const history = chat.history[selected]
  const lastVisibleId = currentMessages.at(-1)?.historyId
  const conversationVisible = !self && (viewportWidth > 720 || mobileConversation) && !about && !friendsOpen && !searchMessages &&
    !(details && viewportWidth < 1280) && pageActive

  useEffect(() => { messagesEnd.current?.scrollIntoView({ behavior: 'smooth', block: 'end' }) }, [currentMessages.at(-1)?.id, selected])
  useEffect(() => { if (selected !== 'self') void chat.loadHistory(selected) }, [selected])
  useEffect(() => { if (about) aboutDialog.current?.showModal(); else aboutDialog.current?.close() }, [about])
  useEffect(() => {
    const active = () => setPageActive(document.visibilityState === 'visible' && document.hasFocus())
    const resize = () => setViewportWidth(window.innerWidth)
    window.addEventListener('focus', active); window.addEventListener('blur', active)
    document.addEventListener('visibilitychange', active); window.addEventListener('resize', resize)
    return () => {
      window.removeEventListener('focus', active); window.removeEventListener('blur', active)
      document.removeEventListener('visibilitychange', active); window.removeEventListener('resize', resize)
    }
  }, [])
  useEffect(() => {
    const end = messagesEnd.current, panel = historyPanel.current
    if (!end || !panel) return
    const observer = new IntersectionObserver(entries => setBottomVisible(entries[0].isIntersecting), { root: panel, threshold: 1 })
    observer.observe(end)
    return () => observer.disconnect()
  }, [])
  useEffect(() => {
    if (!conversationVisible || document.visibilityState !== 'visible' || !document.hasFocus() ||
        !history?.loaded || !lastVisibleId || lastVisibleId !== person?.lastMessageId) return
    const end = messagesEnd.current?.getBoundingClientRect(), panel = historyPanel.current?.getBoundingClientRect()
    if (end && panel && end.top >= panel.top && end.bottom <= panel.bottom) void chat.markRead(selected, lastVisibleId)
  }, [conversationVisible, bottomVisible, history?.loaded, lastVisibleId, person?.lastMessageId, person?.readThrough, selected])

  function select(id: string) {
    setSelected(id)
    setMobileConversation(true)
    setSearchMessages(false)
    setMessageQuery('')
    setEmojiOpen(false)
  }
  async function send() {
    if (!canWrite || !draft.trim() || byteCount > 4096 || sendingRef.current) return
    const text = draft.trim()
    sendingRef.current = true
    setSending(true)
    setDraft('')
    setEmojiOpen(false)
    try {
      if (self) await chat.sendNote(text)
      else if (!await chat.sendPrivate(selected, text)) setDraft(text)
    } finally {
      sendingRef.current = false
      setSending(false)
      draftInput.current?.focus()
    }
  }
  return <div className="workspace-page">
    <div className={`app-shell ${mobileConversation ? 'show-conversation' : ''} ${details ? '' : 'hide-details'}`}>
      {chat.incoming[0] && <section className="friend-notification" aria-label="Yêu cầu kết bạn mới">
        <div className="invitation-summary"><Avatar name={chat.incoming[0].from_user.username} /><div><strong>{displayName(chat.incoming[0].from_user.username)} muốn kết bạn với bạn</strong><p>Kết bạn để nhắn tin bất cứ lúc nào.</p></div></div>
        <div className="friend-request-actions"><GlassButton size="sm" material="tinted" className="bg-slate-100 text-slate-500" disabled={chat.friendBusy} onClick={() => void chat.respondToFriend(chat.incoming[0].friend_request_id, false)}>Từ chối</GlassButton><GlassButton size="sm" material="tinted" className="bg-blue-600 text-white" disabled={chat.friendBusy} onClick={() => void chat.respondToFriend(chat.incoming[0].friend_request_id, true)}>Chấp nhận kết bạn</GlassButton></div>
      </section>}
      <nav className="navigation-rail" aria-label="Điều hướng chính">
        <Brand compact />
        <div className="rail-links">
          <GlassIconButton label="Tin nhắn" active={view === 'all'} onClick={() => { setView('all'); setMobileConversation(false) }} icon={<MessageCircle />} />
          <GlassIconButton label="Người đang online" active={view === 'online'} onClick={() => { setView('online'); setMobileConversation(false) }} icon={<UsersRound />} />
          <GlassIconButton label="Nhóm chat" active={view === 'groups'} onClick={() => { setView('groups'); setMobileConversation(false) }} icon={<MessageSquare />} />
        </div>
        <div className="rail-bottom"><GlassIconButton label="Thông tin ứng dụng" onClick={() => setAbout(true)} icon={<Settings2 />} /><span className="rail-divider" /><GlassIconButton label="Tài khoản của tôi" onClick={() => setAbout(true)} icon={<Avatar name={chat.user.username} size="small" online />} /></div>
      </nav>

      <aside className="conversation-list" aria-label="Danh sách trò chuyện">
        <div className="list-heading"><h1>{view === 'groups' ? 'Nhóm chat' : 'Tin nhắn'}<span>.</span></h1>
          <GlassIconButton label="Tìm bạn mới" onClick={() => { chat.clearSearch(); setFriendsOpen(true) }} icon={<PencilLine />} />
        </div>
        <div className="list-search"><Search /><input ref={searchInput} aria-label="Tìm người dùng" placeholder="Tìm trong bạn bè…" value={query} onChange={event => setQuery(event.target.value)} />{query && <GlassIconButton size="sm" label="Xóa tìm kiếm" onClick={() => setQuery('')} icon={<X />} />}</div>
        {view !== 'groups' && <div className="list-tabs"><GlassTabs<View> aria-label="Lọc cuộc trò chuyện" value={view} onValueChange={setView} options={[{ value: 'all', label: 'Tất cả' }, { value: 'online', label: <span className="online-tab"><span />Online <span className="tab-count">{onlineCount}</span></span> }]} highlightClassName="bg-white" className="bg-slate-100/80" /></div>}
        <div className="list-section-label"><span>{view === 'groups' ? 'KHÔNG GIAN CHUNG' : 'CUỘC TRÒ CHUYỆN'}</span><GlassIconButton size="sm" label={`Lời mời kết bạn (${chat.incoming.length})`} onClick={() => { chat.clearSearch(); setFriendsOpen(true) }} icon={<UsersRound />} /><GlassIconButton size="sm" label="Cập nhật danh sách online" onClick={() => void chat.refresh()} disabled={chat.refreshing} icon={<RefreshCw className={chat.refreshing ? 'animate-spin' : ''} />} /></div>
        <div className="conversation-items">
          {view === 'groups' ? <div className="list-empty"><UsersRound /><h3>Cùng nhau, sắp thôi.</h3><p>Tính năng tạo và tham gia nhóm sẽ có trong phiên bản tiếp theo.</p></div> : <>
            {view === 'all' && (!query || 'ghi chú của tôi'.includes(query.toLowerCase()) || chat.user.username.includes(query.toLowerCase())) && <button className={`conversation-item ${self ? 'selected' : ''}`} onClick={() => select('self')} aria-pressed={self}>
              <Avatar name={chat.user.username} self />
              <span className="conversation-copy"><span className="conversation-name">Ghi chú của tôi <span className="you-label">Bạn</span></span><span className="conversation-preview">{chat.notes.at(-1)?.text ?? 'Một nơi dành cho ý tưởng của bạn'}</span></span>
              {chat.notes.length > 0 && <time>{clock(chat.notes.at(-1)!.time)}</time>}
            </button>}
            {people.map(person => {
              const preview = person.lastMessage
              const mine = preview?.sender_id === chat.user.user_id
              const unread = Boolean(preview && !mine && BigInt(preview.history_id) > BigInt(person.readThrough ?? '0'))
              return <button key={person.user_id} className={`conversation-item ${selected === person.user_id ? 'selected' : ''}`} data-unread={unread || undefined}
                aria-label={`${displayName(person.username)} ${person.online ? 'Đang online' : 'Hiện không online'}`}
                aria-description={preview ? `${unread ? 'Tin nhắn chưa đọc. ' : ''}${mine ? 'Bạn: ' : ''}${preview.text}` : undefined}
                onClick={() => select(person.user_id)} aria-pressed={selected === person.user_id}>
                <Avatar name={person.username} online={person.online} presence />
                <span className="conversation-copy"><span className="conversation-name">{displayName(person.username)}</span>
                  {preview && <span className="conversation-preview">{mine ? 'Bạn: ' : ''}{preview.text}</span>}
                </span>
              </button>
            })}
            {people.length === 0 && <div className="list-empty subtle"><span className="empty-dot-grid">{query ? <Search /> : <UsersRound />}</span><p>{query ? 'Chưa tìm thấy người dùng này.' : view === 'online' ? 'Chưa có bạn bè đang online.' : 'Tìm bạn bằng @username để bắt đầu kết nối.'}</p></div>}
          </>}
        </div>
        <div className="list-footer"><span className="status-dot" /><span>Đã kết nối</span><span className="list-footer-account">@{chat.user.username}</span></div>
      </aside>

      <main className="conversation-panel" aria-label="Nội dung trò chuyện">
        <header className="conversation-header">
          <GlassIconButton className="mobile-back" label="Quay lại danh sách" onClick={() => setMobileConversation(false)} icon={<ArrowLeft />} />
          <Avatar name={self ? chat.user.username : person?.username ?? '?'} size="header-avatar" self={self} online={!self && person?.online} />
          <div className="header-name"><h2>{title}{self && <span className="self-badge"><LockKeyhole /> Chỉ mình tôi</span>}</h2><p>{self ? 'Giữ lại những điều bạn không muốn quên' : person?.online ? 'Đang online' : 'Hiện không online'}</p></div>
          <div className="header-actions">
            <GlassIconButton label={self ? 'Tìm trong ghi chú' : 'Tìm trong cuộc trò chuyện'} disabled={currentMessages.length === 0} active={searchMessages} onClick={() => setSearchMessages(!searchMessages)} icon={<Search />} />
            <GlassIconButton label="Thông tin cuộc trò chuyện" active={details} onClick={() => setDetails(!details)} icon={<Info />} />
          </div>
        </header>
        {searchMessages && <div className="message-search"><Search /><input aria-label="Nội dung cần tìm" placeholder={self ? 'Tìm trong ghi chú của bạn…' : 'Tìm trong cuộc trò chuyện…'} value={messageQuery} onChange={event => setMessageQuery(event.target.value)} autoFocus /><GlassIconButton size="sm" label={self ? 'Đóng tìm kiếm ghi chú' : 'Đóng tìm kiếm cuộc trò chuyện'} onClick={() => { setSearchMessages(false); setMessageQuery('') }} icon={<X />} /></div>}
        {chat.error && <div className="workspace-error" role="alert"><Info /><span>{chat.error}</span><GlassIconButton size="sm" label="Đóng thông báo" onClick={chat.clearError} icon={<X />} /></div>}
        {chat.notice && <div className="chat-notice" role="status"><Info /><span>{chat.notice}</span><GlassIconButton size="sm" label="Đóng trạng thái trò chuyện" onClick={chat.clearNotice} icon={<X />} /></div>}
        <section ref={historyPanel} className="message-history" aria-label="Tin nhắn" aria-live="polite">
          {!self && (history?.loading || history?.failed || history?.before) && <div className="history-toolbar">
            {history.loading ? <span role="status">Đang tải tin nhắn…</span> : <GlassButton size="sm" material="tinted" className="bg-slate-100 text-slate-600" onClick={() => void chat.loadHistory(selected, Boolean(history.before))}>{history.failed ? 'Tải lại lịch sử' : 'Xem tin nhắn cũ hơn'}</GlassButton>}
          </div>}
          {currentMessages.length > 0 ? <>
            <div className="date-divider"><span />{self ? 'Hôm nay' : 'Lịch sử trò chuyện'}<span /></div>
            <div className="notes-intro"><LockKeyhole />{self ? 'Chỉ bạn nhìn thấy các ghi chú này.' : 'Tin nhắn được lưu để bạn xem lại.'}</div>
            <div className="message-stack">{notes.map(note => <Message key={note.id} note={note} privateChat={!self} />)}{notes.length === 0 && <p className="no-matches">Không có nội dung phù hợp.</p>}</div>
          </> : !self && history?.loading ? null : <div className="conversation-welcome">
            <div className="welcome-illustration"><span className="welcome-orbit" /><span className="welcome-note"><NotebookPen /></span><span className="welcome-mini-icon"><Sparkles /></span><span className="welcome-tiny-star">✦</span></div>
            <span className="welcome-kicker">{self ? 'MỘT GÓC NHỎ CỦA RIÊNG BẠN' : 'MỘT KẾT NỐI MỚI'}</span>
            <h2>{self ? 'Ý tưởng hay, đừng để trôi.' : `Gửi một lời chào tới ${title}.`}</h2>
            <p>{self ? <>Một dòng ghi chú, một việc cần làm, hay một ý tưởng bất chợt.<br />Bắt đầu bằng điều bạn đang nghĩ.</> : <>Gửi lời chào đầu tiên tới người bạn của bạn.<br />Tin nhắn vẫn được lưu khi {title} offline.</>}</p>
            {self && <div className="note-suggestions"><GlassButton size="sm" material="tinted" className="bg-slate-100 text-slate-500" iconPosition="start" icon={<Check />} onClick={() => { setDraft('Việc cần làm hôm nay: '); draftInput.current?.focus() }}>Việc cần làm</GlassButton><GlassButton size="sm" material="tinted" className="bg-slate-100 text-slate-500" iconPosition="start" icon={<Sparkles />} onClick={() => { setDraft('Một ý tưởng nhỏ: '); draftInput.current?.focus() }}>Ý tưởng bất chợt</GlassButton></div>}
          </div>}
          <div ref={messagesEnd} className="history-end" />
        </section>
        <div className="composer-area">
          {!self && person?.friend && !person.online && <p className="offline-chat-hint">{title} đang offline. Tin nhắn của bạn vẫn được lưu để họ đọc khi trở lại.</p>}
          <form className={`composer ${!canWrite ? 'unavailable' : ''}`} onSubmit={event => { event.preventDefault(); void send() }}>
            <GlassIconButton disabled title="Chưa hỗ trợ đính kèm" label="Đính kèm tệp — chưa hỗ trợ" icon={<Paperclip />} />
            <textarea ref={draftInput} aria-label={self ? 'Nội dung ghi chú' : 'Nội dung tin nhắn'} placeholder={self ? 'Viết một điều gì đó cho chính bạn…' : `Nhắn cho ${title}…`} rows={1} value={draft} disabled={!canWrite} onChange={event => setDraft(event.target.value)} onKeyDown={event => { if (event.key === 'Enter' && !event.shiftKey && !event.nativeEvent.isComposing) { event.preventDefault(); void send() } }} />
            <GlassIconButton label="Chọn biểu tượng cảm xúc" aria-expanded={emojiOpen} active={emojiOpen} disabled={!canWrite} onClick={() => setEmojiOpen(!emojiOpen)} icon={<Smile />} />
            <GlassButton type="submit" material="tinted" className="w-10 bg-blue-600 !px-0 text-white" aria-label={self ? 'Gửi ghi chú' : 'Gửi tin nhắn'} disabled={!canWrite || !draft.trim() || byteCount > 4096 || sending}><Send /></GlassButton>
          </form>
          {emojiOpen && <div className="emoji-picker" aria-label="Biểu tượng cảm xúc">{['👋', '😊', '💙', '✨', '👍', '🎉', '💡', '✅'].map(emoji => <GlassIconButton key={emoji} size="sm" label={`Chèn ${emoji}`} onClick={() => { setDraft(draft + emoji); setEmojiOpen(false); draftInput.current?.focus() }} icon={<span className="text-lg">{emoji}</span>} />)}</div>}
          <div className={`composer-caption ${byteCount > 4096 ? 'over-limit' : ''}`}><span>{byteCount > 4096 ? self ? 'Ghi chú vượt giới hạn 4096 byte.' : 'Tin nhắn vượt giới hạn 4096 byte.' : self ? 'Ghi chú chỉ được giữ trong phiên hiện tại.' : 'Tin nhắn được lưu trong cuộc trò chuyện.'}</span><span>Enter để gửi <span className="caption-dot">·</span> Shift + Enter để xuống dòng</span></div>
        </div>
      </main>

      {details && <aside className="details-panel" aria-label="Thông tin cuộc trò chuyện">
        <GlassIconButton size="sm" className="close-details" label="Đóng thông tin" onClick={() => setDetails(false)} icon={<X />} />
        <div className="detail-profile"><Avatar name={self ? chat.user.username : person?.username ?? '?'} size="large" self={self} online={!self && person?.online} /><h2>{title}</h2><p>{self ? `@${chat.user.username}` : `@${person?.username ?? ''}`}</p><span className={`profile-label ${self ? '' : 'green'}`}>{self ? <><LockKeyhole /> Không gian cá nhân</> : <><span className={person?.online ? 'status-dot' : 'status-dot offline'} /> {person?.online ? 'Đang online' : 'Không online'}</>}</span></div>
        <div className="detail-divider" />
        <h3 className="detail-section-title">THÔNG TIN</h3>
        <div className="detail-info-row"><span className="detail-info-icon"><NotebookPen /></span><div><strong>{self ? 'Dành riêng cho bạn' : 'Kết nối trực tiếp'}</strong><p>{self ? 'Ghi lại những điều quan trọng' : 'Cập nhật trạng thái theo thời gian thực'}</p></div></div>
        <div className="detail-info-row"><span className="detail-info-icon"><LockKeyhole /></span><div><strong>{self ? 'Chỉ trong phiên hiện tại' : 'Lịch sử trò chuyện'}</strong><p>{self ? 'Ghi chú sẽ xoá khi đăng xuất' : 'Đăng nhập lại để xem tin nhắn cũ'}</p></div></div>
        <div className="detail-tip"><Sparkles /><strong>{self ? 'Một ý tưởng nhỏ mỗi ngày' : 'Mọi kết nối đều có ý nghĩa'}</strong><p>{self ? 'Đôi khi, chỉ cần viết ra là mọi thứ đã rõ ràng hơn một chút.' : 'Bạn bè có thể nhắn tin bất cứ lúc nào, kể cả khi người kia offline.'}</p></div>
        <div className="detail-bottom"><span className="detail-bottom-title">ĐANG ĐĂNG NHẬP</span><div><Avatar name={chat.user.username} size="small" online /><span><strong>{displayName(chat.user.username)}</strong><small>Tài khoản của bạn</small></span><GlassIconButton size="sm" tone="danger" label="Đăng xuất" disabled={chat.loggingOut} onClick={() => void chat.logout()} icon={<LogOut />} /></div></div>
      </aside>}
    </div>
    {friendsOpen && <FriendsDialog chat={chat} onClose={() => setFriendsOpen(false)} onSelect={peer => { setView('all'); select(peer.user_id); setFriendsOpen(false) }} />}
    <footer className="workspace-footer"><Brand /><span>Mỗi lời chào, một kết nối.</span><span className="footer-connection"><span className="status-dot" /> Bạn đang online</span></footer>
    <dialog ref={aboutDialog} className="about-dialog" onCancel={() => setAbout(false)} onClick={event => { if (event.target === event.currentTarget) setAbout(false) }} aria-labelledby="about-title"><GlassIconButton size="sm" className="about-close" label="Đóng thông tin ứng dụng" onClick={() => setAbout(false)} icon={<X />} /><Brand /><h2 id="about-title">Một không gian nhỏ để kết nối.</h2><p>Trò chuyện riêng, xem bạn bè đang online và giữ lại ý tưởng trong ghi chú cá nhân.</p><p>Chat nhóm sẽ được bổ sung trong phiên bản tiếp theo.</p><div className="account-dialog-row"><Avatar name={chat.user.username} size="small" online /><span>@{chat.user.username}</span><GlassButton size="sm" material="tinted" className="bg-rose-50 text-rose-600" icon={<LogOut />} disabled={chat.loggingOut} onClick={() => void chat.logout()}>Đăng xuất</GlassButton></div><GlassButton material="tinted" className="mt-5 bg-blue-600 text-white" onClick={() => setAbout(false)}>Đã hiểu</GlassButton></dialog>
  </div>
}

export default function App() {
  const chat = useChat()
  return chat.user ? <Workspace chat={{ ...chat, user: chat.user }} /> : <Login chat={chat} />
}
