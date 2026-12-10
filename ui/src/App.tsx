import { useEffect, useRef, useState, type FormEvent } from 'react'
import { ArrowLeft, ArrowRight, Check, CheckCheck,
  Eye, EyeOff, Info, LockKeyhole, LogOut, MessageCircle, MessageSquare,
  NotebookPen, Paperclip, PencilLine, RefreshCw, Search, Send, Settings2,
  ShieldCheck, Smile, Sparkles, UsersRound, Wifi, X } from 'lucide-react'
import { GlassButton } from '@/components/liquid-glass/glass-button'
import { GlassTabs } from '@/components/liquid-glass/glass-tabs'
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

function Avatar({ name, size = '', online = false, self = false }: {
  name: string; size?: string; online?: boolean; self?: boolean
}) {
  const color = ['blue', 'mint', 'peach', 'lilac'][name.charCodeAt(0) % 4]
  return <span className={`avatar ${color} ${size}`} aria-hidden="true">
    {self ? <NotebookPen /> : name.slice(0, 1).toUpperCase()}
    {online && <span className="online-dot" />}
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
            <div className="form-input"><LockKeyhole /><input id="password" name="password" type={visible ? 'text' : 'password'} autoComplete="current-password" placeholder="Nhập mật khẩu" value={password} onChange={event => setPassword(event.target.value)} required minLength={8} disabled={chat.loggingIn} /><button type="button" aria-label={visible ? 'Ẩn mật khẩu' : 'Hiện mật khẩu'} aria-pressed={visible} onClick={() => setVisible(!visible)}>{visible ? <EyeOff /> : <Eye />}</button></div>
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

function Message({ note }: { note: Note }) {
  return <article className={`message-row ${note.status === 'failed' ? 'failed' : ''}`}>
    <div className="message-bubble">{note.text}</div>
    <div className="message-meta"><time dateTime={note.time}>{clock(note.time)}</time>
      {note.status === 'sending' ? <span>Đang gửi…</span> : note.status === 'failed' ? <span>Chưa gửi được</span> : <CheckCheck aria-label="Đã nhận lại ghi chú" />}
    </div>
  </article>
}

function Workspace({ chat }: { chat: Chat & { user: NonNullable<Chat['user']> } }) {
  const [selected, setSelected] = useState('self')
  const [view, setView] = useState<View>('all')
  const [query, setQuery] = useState('')
  const [draft, setDraft] = useState('')
  const [details, setDetails] = useState(() => window.innerWidth >= 1280)
  const [mobileConversation, setMobileConversation] = useState(false)
  const [emojiOpen, setEmojiOpen] = useState(false)
  const [searchMessages, setSearchMessages] = useState(false)
  const [messageQuery, setMessageQuery] = useState('')
  const [about, setAbout] = useState(false)
  const searchInput = useRef<HTMLInputElement>(null)
  const draftInput = useRef<HTMLTextAreaElement>(null)
  const messagesEnd = useRef<HTMLDivElement>(null)
  const aboutDialog = useRef<HTMLDialogElement>(null)
  const self = selected === 'self'
  const person = chat.people.find(item => item.user_id === selected)
  const title = self ? 'Ghi chú của tôi' : displayName(person?.username ?? 'Người dùng')
  const onlineCount = chat.people.filter(item => item.online).length
  const people = chat.people.filter(person => person.username.toLowerCase().includes(query.toLowerCase()) && (view !== 'online' || person.online))
  const notes = chat.notes.filter(note => note.text.toLowerCase().includes(messageQuery.toLowerCase()))
  const byteCount = new TextEncoder().encode(draft).length

  useEffect(() => { messagesEnd.current?.scrollIntoView({ behavior: 'smooth', block: 'end' }) }, [chat.notes.length, selected])
  useEffect(() => { if (about) aboutDialog.current?.showModal(); else aboutDialog.current?.close() }, [about])

  function select(id: string) {
    setSelected(id)
    setMobileConversation(true)
    setSearchMessages(false)
    setMessageQuery('')
    setEmojiOpen(false)
  }
  async function send() {
    if (!self || !draft.trim() || byteCount > 4096) return
    const text = draft.trim()
    setDraft('')
    setEmojiOpen(false)
    await chat.sendNote(text)
    draftInput.current?.focus()
  }
  return <div className="workspace-page">
    <div className={`app-shell ${mobileConversation ? 'show-conversation' : ''} ${details ? '' : 'hide-details'}`}>
      <nav className="navigation-rail" aria-label="Điều hướng chính">
        <Brand compact />
        <div className="rail-links">
          <button className={view !== 'groups' && view !== 'online' ? 'rail-button active' : 'rail-button'} aria-label="Tin nhắn" aria-pressed={view === 'all'} onClick={() => { setView('all'); setMobileConversation(false) }}><MessageCircle /><span className="rail-active-dot" /></button>
          <button className={`rail-button ${view === 'online' ? 'active' : ''}`} aria-label="Người đang online" aria-pressed={view === 'online'} onClick={() => { setView('online'); setMobileConversation(false) }}><UsersRound /></button>
          <button className={`rail-button ${view === 'groups' ? 'active' : ''}`} aria-label="Nhóm chat" aria-pressed={view === 'groups'} onClick={() => { setView('groups'); setMobileConversation(false) }}><MessageSquare /></button>
        </div>
        <div className="rail-bottom"><button className="rail-button" aria-label="Thông tin ứng dụng" onClick={() => setAbout(true)}><Settings2 /></button><span className="rail-divider" /><button className="rail-profile" aria-label="Tài khoản của tôi" onClick={() => setAbout(true)}><Avatar name={chat.user.username} size="small" online /></button></div>
      </nav>

      <aside className="conversation-list" aria-label="Danh sách trò chuyện">
        <div className="list-heading"><h1>{view === 'groups' ? 'Nhóm chat' : 'Tin nhắn'}<span>.</span></h1>
          <GlassButton material="tinted" className="w-10 bg-slate-100 !px-0 text-slate-600" aria-label="Tìm người để trò chuyện" title="Tìm người để trò chuyện" onClick={() => { setView('all'); searchInput.current?.focus() }}><PencilLine /></GlassButton>
        </div>
        <div className="list-search"><Search /><input ref={searchInput} aria-label="Tìm người dùng" placeholder="Tìm một người bạn…" value={query} onChange={event => setQuery(event.target.value)} />{query && <button aria-label="Xóa tìm kiếm" onClick={() => setQuery('')}><X /></button>}</div>
        {view !== 'groups' && <div className="list-tabs"><GlassTabs<View> aria-label="Lọc cuộc trò chuyện" value={view} onValueChange={setView} options={[{ value: 'all', label: 'Tất cả' }, { value: 'online', label: <span className="online-tab"><span />Online <span className="tab-count">{onlineCount}</span></span> }]} highlightClassName="bg-white" className="bg-slate-100/80" /></div>}
        <div className="list-section-label"><span>{view === 'groups' ? 'KHÔNG GIAN CHUNG' : 'CUỘC TRÒ CHUYỆN'}</span><button onClick={() => void chat.refresh()} disabled={chat.refreshing} aria-label="Cập nhật danh sách online" title="Cập nhật danh sách online"><RefreshCw className={chat.refreshing ? 'animate-spin' : ''} /></button></div>
        <div className="conversation-items">
          {view === 'groups' ? <div className="list-empty"><UsersRound /><h3>Cùng nhau, sắp thôi.</h3><p>Tính năng tạo và tham gia nhóm sẽ có trong phiên bản tiếp theo.</p></div> : <>
            {view === 'all' && (!query || 'ghi chú của tôi'.includes(query.toLowerCase()) || chat.user.username.includes(query.toLowerCase())) && <button className={`conversation-item ${self ? 'selected' : ''}`} onClick={() => select('self')} aria-pressed={self}>
              <Avatar name={chat.user.username} self />
              <span className="conversation-copy"><span className="conversation-name">Ghi chú của tôi <span className="you-label">Bạn</span></span><span className="conversation-preview">{chat.notes.at(-1)?.text ?? 'Một nơi dành cho ý tưởng của bạn'}</span></span>
              {chat.notes.length > 0 && <time>{clock(chat.notes.at(-1)!.time)}</time>}
            </button>}
            {people.map(person => <button key={person.user_id} className={`conversation-item ${selected === person.user_id ? 'selected' : ''}`} onClick={() => select(person.user_id)} aria-pressed={selected === person.user_id}>
              <Avatar name={person.username} online={person.online} />
              <span className="conversation-copy"><span className="conversation-name">{displayName(person.username)}</span><span className="conversation-preview">{person.online ? 'Đang online · Sẵn sàng kết nối' : 'Hiện không online'}</span></span>
            </button>)}
            {people.length === 0 && <div className="list-empty subtle"><span className="empty-dot-grid">{query ? <Search /> : <UsersRound />}</span><p>{query ? 'Chưa tìm thấy người dùng này.' : 'Khi có bạn bè online, họ sẽ xuất hiện ở đây.'}</p></div>}
          </>}
        </div>
        <div className="list-footer"><span className="status-dot" /><span>Đã kết nối</span><span className="list-footer-account">@{chat.user.username}</span></div>
      </aside>

      <main className="conversation-panel" aria-label="Nội dung trò chuyện">
        <header className="conversation-header">
          <button className="mobile-back" aria-label="Quay lại danh sách" onClick={() => setMobileConversation(false)}><ArrowLeft /></button>
          <Avatar name={self ? chat.user.username : person?.username ?? '?'} size="header-avatar" self={self} online={!self && person?.online} />
          <div className="header-name"><h2>{title}{self && <span className="self-badge"><LockKeyhole /> Chỉ mình tôi</span>}</h2><p>{self ? 'Giữ lại những điều bạn không muốn quên' : person?.online ? 'Đang online' : 'Hiện không online'}</p></div>
          <div className="header-actions">
            <GlassButton material="tinted" className="w-10 bg-slate-100 !px-0 text-slate-500" aria-label="Tìm trong ghi chú" disabled={!self} onClick={() => setSearchMessages(!searchMessages)}><Search /></GlassButton>
            <GlassButton material="tinted" className={`w-10 !px-0 ${details ? 'bg-blue-50 text-blue-600' : 'bg-slate-100 text-slate-500'}`} aria-label="Thông tin cuộc trò chuyện" aria-pressed={details} onClick={() => setDetails(!details)}><Info /></GlassButton>
          </div>
        </header>
        {searchMessages && <div className="message-search"><Search /><input aria-label="Nội dung cần tìm" placeholder="Tìm trong ghi chú của bạn…" value={messageQuery} onChange={event => setMessageQuery(event.target.value)} autoFocus /><button aria-label="Đóng tìm kiếm ghi chú" onClick={() => { setSearchMessages(false); setMessageQuery('') }}><X /></button></div>}
        {chat.error && <div className="workspace-error" role="alert"><Info /><span>{chat.error}</span><button aria-label="Đóng thông báo" onClick={chat.clearError}><X /></button></div>}
        <section className="message-history" aria-label="Tin nhắn" aria-live="polite">
          {self && chat.notes.length > 0 ? <>
            <div className="date-divider"><span />Hôm nay<span /></div>
            <div className="notes-intro"><LockKeyhole />Chỉ bạn nhìn thấy các ghi chú này.</div>
            <div className="message-stack">{notes.map(note => <Message key={note.id} note={note} />)}{notes.length === 0 && <p className="no-matches">Không có ghi chú phù hợp.</p>}</div>
          </> : <div className="conversation-welcome">
            <div className="welcome-illustration"><span className="welcome-orbit" /><span className="welcome-note"><NotebookPen /></span><span className="welcome-mini-icon"><Sparkles /></span><span className="welcome-tiny-star">✦</span></div>
            <span className="welcome-kicker">{self ? 'MỘT GÓC NHỎ CỦA RIÊNG BẠN' : 'MỘT KẾT NỐI MỚI'}</span>
            <h2>{self ? 'Ý tưởng hay, đừng để trôi.' : `Gửi một lời chào tới ${title}.`}</h2>
            <p>{self ? <>Một dòng ghi chú, một việc cần làm, hay một ý tưởng bất chợt.<br />Bắt đầu bằng điều bạn đang nghĩ.</> : <>Bạn đã tìm thấy {title} trong danh sách người dùng.<br />Chat riêng sẽ có trong phiên bản tiếp theo.</>}</p>
            {self && <div className="note-suggestions"><button onClick={() => { setDraft('Việc cần làm hôm nay: '); draftInput.current?.focus() }}><Check />Việc cần làm</button><button onClick={() => { setDraft('Một ý tưởng nhỏ: '); draftInput.current?.focus() }}><Sparkles />Ý tưởng bất chợt</button></div>}
          </div>}
          <div ref={messagesEnd} />
        </section>
        <div className="composer-area">
          {!self && <div className="feature-notice"><Info />Chưa hỗ trợ gửi tin cho người khác ở phiên bản này.</div>}
          <form className={`composer ${!self ? 'unavailable' : ''}`} onSubmit={event => { event.preventDefault(); void send() }}>
            <button type="button" className="composer-tool" disabled title="Chưa hỗ trợ đính kèm" aria-label="Đính kèm tệp — chưa hỗ trợ"><Paperclip /></button>
            <textarea ref={draftInput} aria-label="Nội dung ghi chú" placeholder={self ? 'Viết một điều gì đó cho chính bạn…' : 'Chat riêng sẽ sớm có mặt…'} rows={1} value={self ? draft : ''} disabled={!self} onChange={event => setDraft(event.target.value)} onKeyDown={event => { if (event.key === 'Enter' && !event.shiftKey && !event.nativeEvent.isComposing) { event.preventDefault(); void send() } }} />
            <button type="button" className="composer-tool emoji-toggle" aria-label="Chọn biểu tượng cảm xúc" aria-expanded={emojiOpen} disabled={!self} onClick={() => setEmojiOpen(!emojiOpen)}><Smile /></button>
            <GlassButton type="submit" material="tinted" className="w-10 bg-blue-600 !px-0 text-white" aria-label="Gửi ghi chú" disabled={!self || !draft.trim() || byteCount > 4096}><Send /></GlassButton>
          </form>
          {emojiOpen && <div className="emoji-picker" aria-label="Biểu tượng cảm xúc">{['👋', '😊', '💙', '✨', '👍', '🎉', '💡', '✅'].map(emoji => <button key={emoji} aria-label={`Chèn ${emoji}`} onClick={() => { setDraft(draft + emoji); setEmojiOpen(false); draftInput.current?.focus() }}>{emoji}</button>)}</div>}
          <div className={`composer-caption ${byteCount > 4096 ? 'over-limit' : ''}`}><span>{byteCount > 4096 ? 'Ghi chú vượt giới hạn 4096 byte.' : self ? 'Ghi chú chỉ được giữ trong phiên hiện tại.' : 'Bạn vẫn có thể sử dụng Ghi chú của tôi.'}</span><span>Enter để gửi <span className="caption-dot">·</span> Shift + Enter để xuống dòng</span></div>
        </div>
      </main>

      {details && <aside className="details-panel" aria-label="Thông tin cuộc trò chuyện">
        <button className="close-details" aria-label="Đóng thông tin" onClick={() => setDetails(false)}><X /></button>
        <div className="detail-profile"><Avatar name={self ? chat.user.username : person?.username ?? '?'} size="large" self={self} online={!self && person?.online} /><h2>{title}</h2><p>{self ? `@${chat.user.username}` : `@${person?.username ?? ''}`}</p><span className={`profile-label ${self ? '' : 'green'}`}>{self ? <><LockKeyhole /> Không gian cá nhân</> : <><span className={person?.online ? 'status-dot' : 'status-dot offline'} /> {person?.online ? 'Đang online' : 'Không online'}</>}</span></div>
        <div className="detail-divider" />
        <h3 className="detail-section-title">THÔNG TIN</h3>
        <div className="detail-info-row"><span className="detail-info-icon"><NotebookPen /></span><div><strong>{self ? 'Dành riêng cho bạn' : 'Kết nối trực tiếp'}</strong><p>{self ? 'Ghi lại những điều quan trọng' : 'Cập nhật trạng thái theo thời gian thực'}</p></div></div>
        <div className="detail-info-row"><span className="detail-info-icon"><LockKeyhole /></span><div><strong>{self ? 'Chỉ trong phiên hiện tại' : 'Chat riêng sắp có mặt'}</strong><p>{self ? 'Ghi chú sẽ xoá khi đăng xuất' : 'Bạn có thể quay lại sau'}</p></div></div>
        <div className="detail-tip"><Sparkles /><strong>{self ? 'Một ý tưởng nhỏ mỗi ngày' : 'Mọi kết nối đều có ý nghĩa'}</strong><p>{self ? 'Đôi khi, chỉ cần viết ra là mọi thứ đã rõ ràng hơn một chút.' : 'Trong lúc chờ, thử viết một điều gì đó trong Ghi chú của tôi nhé.'}</p></div>
        <div className="detail-bottom"><span className="detail-bottom-title">ĐANG ĐĂNG NHẬP</span><div><Avatar name={chat.user.username} size="small" online /><span><strong>{displayName(chat.user.username)}</strong><small>Tài khoản của bạn</small></span><button aria-label="Đăng xuất" title="Đăng xuất" disabled={chat.loggingOut} onClick={() => void chat.logout()}><LogOut /></button></div></div>
      </aside>}
    </div>
    <footer className="workspace-footer"><Brand /><span>Mỗi lời chào, một kết nối.</span><span className="footer-connection"><span className="status-dot" /> Bạn đang online</span></footer>
    <dialog ref={aboutDialog} className="about-dialog" onCancel={() => setAbout(false)} onClick={event => { if (event.target === event.currentTarget) setAbout(false) }} aria-labelledby="about-title"><button className="about-close" aria-label="Đóng thông tin ứng dụng" onClick={() => setAbout(false)}><X /></button><Brand /><h2 id="about-title">Một không gian nhỏ để kết nối.</h2><p>Đăng nhập, xem bạn bè đang online và giữ lại ý tưởng trong ghi chú cá nhân.</p><p>Chat riêng và nhóm sẽ được bổ sung trong các phiên bản tiếp theo.</p><div className="account-dialog-row"><Avatar name={chat.user.username} size="small" online /><span>@{chat.user.username}</span><button disabled={chat.loggingOut} onClick={() => void chat.logout()}><LogOut />Đăng xuất</button></div><GlassButton material="tinted" className="mt-5 bg-blue-600 text-white" onClick={() => setAbout(false)}>Đã hiểu</GlassButton></dialog>
  </div>
}

export default function App() {
  const chat = useChat()
  return chat.user ? <Workspace chat={{ ...chat, user: chat.user }} /> : <Login chat={chat} />
}
