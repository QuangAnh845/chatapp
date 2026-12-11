# Giao thức chat TCP — phiên bản 1

## 1. Phạm vi và trạng thái triển khai

Tài liệu này là hợp đồng giao tiếp cho sản phẩm cuối trong
[REQUIREMENTS.md](REQUIREMENTS.md). Mỗi thao tác được đánh dấu theo mốc:

- **M0, đã chạy:** kết nối, HELLO, client PING, ECHO, RESPONSE, ERROR và framing.
- **M1, đã chạy:** LOGIN, LOGOUT, ONLINE_LIST và sự kiện online/offline.
- **M2, đã chạy:** tìm username, kết bạn, nhắn riêng online/offline và lịch sử SQLite.
- **M3, đã chạy:** nhóm, lời mời, thành viên, tin/lịch sử nhóm và cursor đọc SQLite.
- **M4, chưa làm:** server PING và client PONG cho heartbeat.

Thao tác đã được đặc tả nhưng chưa triển khai trả `NOT_IMPLEMENTED`.
Tên không có trong đặc tả trả `UNKNOWN_TYPE`.

## 2. Tầng truyền và đóng khung

Một kết nối TCP/IPv4 tồn tại từ lúc mở client đến lúc quit/logout/mất kết nối.
TCP không cung cấp ranh giới thông điệp; không được giả định một `send()` tương
ứng một `recv()`.

```text
offset 0..3 : uint32 độ dài N của JSON payload, big-endian/network byte order
offset 4..  : đúng N byte JSON UTF-8, không có byte NUL hoặc newline kết thúc bắt buộc
```

- `1 <= N <= 65536`, không tính header 4 byte. Header `00 01 00 00` là 65536 byte.
- Giữ lại header/body chưa đủ; tách được nhiều frame trong một lần đọc.
- Ghi chưa hết phải tiếp tục từ offset đã gửi; không gửi lại từ đầu frame.
- Header có N bằng 0 hoặc lớn hơn 65536: đóng kết nối ngay, không cố tìm lại biên.
- EOF giữa frame: bỏ phần chưa đủ và đóng kết nối.
- EOF sau frame đầy đủ: server được gửi hết phản hồi đã xếp hàng rồi đóng.
- Nếu client đóng chiều gửi khi LOGIN còn đang xác thực, LOGIN bị hủy và kết quả
  worker về sau bị bỏ qua. Chỉ phản hồi đã xếp hàng mới được gửi nốt.
- JSON không hợp lệ, UTF-8 lỗi, số không biểu diễn được hoặc nesting sâu hơn 32
  theo độ sâu parser: trả INVALID_JSON; có thể tiếp tục frame kế tiếp.
- Frame dở quá 15 giây hoặc hàng đợi không ghi tiến triển quá 30 giây: đóng kết nối.
- Hàng đợi gửi vượt 1 MiB/kết nối: đóng kết nối chậm đó.

Server giới hạn 64 kết nối. Kết nối vượt giới hạn được đóng trước HELLO;
client không được xem TCP connect thành công là đăng nhập thành công.

## 3. Envelope

### 3.1. Client request

```json
{
  "version": 1,
  "type": "ECHO",
  "request_id": "req-1",
  "payload": {"text": "Xin chào"}
}
```

| Trường | Quy tắc |
|---|---|
| version | Số nguyên 1; không chấp nhận 1.0 hoặc chuỗi "1" |
| type | Chuỗi tên thao tác, 1..64 byte |
| request_id | Chuỗi 1..64 byte do client cấp; client phải dùng ID mới cho mỗi request trong phiên |
| payload | JSON object, kể cả khi không có tham số thì dùng `{}` |

Các trường mở rộng không được mô tả không có hiệu lực. Server tự xác định
sender_id từ phiên; không sử dụng trường sender_id do client thêm vào.
request_id dùng đối chiếu phản hồi, chưa có cơ chế deduplication hay exactly-once.
Không tự retry request thay đổi trạng thái khi chưa biết kết quả.

### 3.2. Phản hồi thành công

```json
{
  "version": 1,
  "type": "RESPONSE",
  "request_id": "req-1",
  "payload": {
    "operation": "ECHO",
    "result": {"text": "Xin chào"}
  }
}
```

Mỗi request hợp lệ nhận một RESPONSE hoặc ERROR, trừ khi kết nối bị đóng.
RESPONSES cho cùng kết nối giữ thứ tự xử lý, nhưng sự kiện có thể xen giữa.
LOGIN hoàn thành bất đồng bộ; luôn đối chiếu bằng request_id,
không suy luận phản hồi của request nào dựa trên thứ tự đọc.

Thành công chỉ xác nhận server chấp nhận thao tác, không xác nhận người nhận
đã đọc hoặc đã nhận ở tầng ứng dụng. Nếu ECHO làm JSON phản hồi vượt 65536 byte,
server trả RESPONSE_TOO_LARGE thay vì phát frame quá giới hạn.

### 3.3. Phản hồi lỗi

```json
{
  "version": 1,
  "type": "ERROR",
  "request_id": "req-2",
  "payload": {
    "code": "NOT_IMPLEMENTED",
    "message": "operation is specified but not implemented yet"
  }
}
```

request_id là `null` khi JSON không đọc được hoặc ID thiếu/sai kiểu/sai độ dài.
Nếu ID hợp lệ nhưng trường khác sai, server vẫn phản hồi đúng ID đó.
Client xử lý theo code, không phụ thuộc ngôn ngữ hoặc nội dung message.

### 3.4. Server event

```json
{
  "version": 1,
  "type": "USER_ONLINE",
  "event_id": "ev-15",
  "payload": {"user": {"user_id": "u2", "username": "bob"}}
}
```

Event không có request_id. event_id phân biệt sự kiện trong một kết nối, không
phải offset để phát lại sau reconnect. HELLO luôn có event_id `hello`, một lần
cho mỗi kết nối. Các event nghiệp vụ dùng ID tăng dần do server cấp.

ID user/group/chat/request/invite/message đều là chuỗi opaque. Client không
phân tích prefix hoặc tự tạo ID nghiệp vụ. ID bạn bè, yêu cầu kết bạn và tin đã lưu
giữ qua restart; request_id và event_id chỉ dùng đối chiếu phiên. Timestamp dùng
UTC ISO 8601, ví dụ `2026-12-10T04:00:00Z`.

## 4. Kết nối và thao tác hạ tầng

### HELLO — server → client, M0

Gửi ngay sau accept, trước các phản hồi khác:

```json
{
  "version": 1,
  "type": "HELLO",
  "event_id": "hello",
  "payload": {
    "server": "chatapp",
    "stage": "groups",
    "max_payload_bytes": 65536,
    "implemented_operations": ["PING", "ECHO", "LOGIN", "LOGOUT", "ONLINE_LIST", "USER_SEARCH", "FRIEND_REQUEST", "FRIEND_RESPOND", "FRIEND_REQUESTS", "FRIEND_LIST", "PRIVATE_MESSAGE", "CHAT_LIST", "CHAT_HISTORY", "CHAT_MARK_READ", "GROUP_CREATE", "GROUP_LIST", "GROUP_MEMBERS", "GROUP_INVITE", "GROUP_INVITES", "GROUP_INVITE_ACCEPT", "GROUP_INVITE_REJECT", "GROUP_LEAVE", "GROUP_MESSAGE", "GROUP_HISTORY", "GROUP_MARK_READ"]
  }
}
```

HELLO không có nghĩa client đã đăng nhập. Khi thêm nghiệp vụ, cập nhật stage
và implemented_operations tương ứng; client không suy luận chức năng chỉ từ version.

### PING — client → server, M0

Request payload `{}`; result `{"pong":true}`. Dùng kiểm tra kết nối, không yêu cầu
đăng nhập. Không thay thế PONG của heartbeat tương lai.

### ECHO — client → server, M0

Payload là object bất kỳ trong giới hạn frame/nesting; result là chính object đó.
Chỉ trả về người gửi. Giới hạn nội dung chat 4096 byte không áp dụng cho ECHO.
Nếu thêm envelope phản hồi làm vượt giới hạn nesting, trả INVALID_REQUEST.

### PING — server event, M4

Payload `{"nonce":"hb-1"}`. Server kiểm tra theo chu kỳ 10 giây, client phải đáp
bằng request PONG chứa nonce gần nhất đã nhận. Lưu các nonce đã phát trong cửa sổ
30 giây; PONG cho một nonce còn hiệu lực và chưa dùng mới cập nhật thời điểm sống.
Không làm mất hiệu lực nonce cũ chỉ vì server đã phát nonce kế tiếp.

### PONG — client request, M4

Payload `{"nonce":"hb-1"}`; result `{}`. Nonce sai, đã dùng hoặc quá hạn trả
INVALID_STATE. Kể từ accept, quá 30 giây không có PONG hợp lệ thì server đóng
kết nối với reason `heartbeat_timeout` trong các sự kiện nghiệp vụ liên quan.
PING từ client và các request khác không tự động tính là PONG.

## 5. Đăng nhập và online — M1

Kiểu dữ liệu dùng chung:

```text
User       = {user_id: string, username: string}
Member     = {user_id: string, username: string, join_order: string (int64)}
Group      = {group_id: string, name: string, owner_id: string, member_count: integer}
```

| Request | Payload bắt buộc | Result | Lỗi nghiệp vụ chính |
|---|---|---|---|
| LOGIN | username, password | user: User; online_users: User[]; groups: Group[] | INVALID_CREDENTIALS, ALREADY_ONLINE, ALREADY_AUTHENTICATED, AUTH_IN_PROGRESS, LIMIT_EXCEEDED |
| LOGOUT | `{}` | `{}` | UNAUTHENTICATED |
| ONLINE_LIST | `{}` | users: User[] | UNAUTHENTICATED |

- username: ASCII `[a-zA-Z0-9_]`, 3..32 byte, phân biệt hoa/thường.
- password: chuỗi 8..128 byte; không ghi log. Tài khoản tạo sẵn thỏa giới hạn này.
- LOGIN chỉ được dùng trước xác thực; một lần xác thực đang chạy thì LOGIN tiếp
  theo trả AUTH_IN_PROGRESS. Thao tác nghiệp vụ lúc đó vẫn trả UNAUTHENTICATED.
- Hàng đợi có tối đa 32 công việc chưa được lấy kết quả; đầy thì LOGIN trả
  LIMIT_EXCEEDED và phiên vẫn được thử lại. PING/ECHO vẫn dùng được khi đang xác thực.
- Login thành công xếp RESPONSE chứa snapshot trước các event mới của chính phiên đó.
- online_users/users loại chính người yêu cầu. Danh sách sắp theo username.
- Sai username và sai password cùng trả INVALID_CREDENTIALS.
- Phiên thứ hai nhận ALREADY_ONLINE, không thay thế phiên thứ nhất.
- LOGOUT xếp RESPONSE trước khi đóng, đồng thời dọn trạng thái đúng một lần.
- Trường groups trong LOGIN giữ `[]` để tương thích; tải nhóm bằng GROUP_LIST.
  LOGOUT ngừng nhận lệnh mới;
  các frame gửi sau LOGOUT trong cùng batch không được xử lý.

| Event | Người nhận | Payload |
|---|---|---|
| USER_ONLINE | Các user đã đăng nhập khác | user: User |
| USER_OFFLINE | Các user đã đăng nhập khác | user_id, reason |

reason offline: `logout`, `connection_closed`, `socket_error`, `heartbeat_timeout`,
`slow_consumer`, `protocol_error`. Khi server chết, không bảo đảm phát được event;
client phải tự xử lý socket đóng/lỗi.

## 6. Bạn bè và tin riêng — M2

Luồng kết bạn thay thế hoàn toàn lời mời mở chat riêng. CHAT_REQUEST, CHAT_ACCEPT,
CHAT_REJECT và CHAT_END đã bị bỏ, trả UNKNOWN_TYPE. Không có slot chat/bận hoặc
thời hạn 60 giây cho yêu cầu kết bạn. Các thao tác bên dưới yêu cầu đăng nhập.

| Request | Payload | Result |
|---|---|---|
| USER_SEARCH | username | user: User hoặc null, relationship, friend_request_id hoặc null |
| FRIEND_REQUEST | target_user_id | friend_request_id, from_user: User, to_user: User |
| FRIEND_RESPOND | friend_request_id, accept: boolean | friend_request_id, users: User[2] |
| FRIEND_REQUESTS | `{}` | incoming: FriendRequest[], outgoing: FriendRequest[] |
| FRIEND_LIST | after_user_id tùy chọn | users: User[], last_message_ids: object, conversations: object, next_after_user_id hoặc null |
| PRIVATE_MESSAGE | peer_user_id, text | message_id, accepted_at |
| CHAT_LIST | after_user_id tùy chọn | Alias của FRIEND_LIST |
| CHAT_HISTORY | peer_user_id, before tùy chọn | peer: User, messages: StoredMessage[], next_before hoặc null |
| CHAT_MARK_READ | peer_user_id, history_id | peer_user_id, read_through |

USER_SEARCH tìm chính xác username ASCII 3..32 byte, phân biệt hoa/thường như
LOGIN, bỏ một tiền tố @ nếu có. Không yêu cầu người được tìm online. relationship
là self, friend, incoming, outgoing hoặc none. Không trả hash hay mật khẩu.
FriendRequest gồm friend_request_id, from_user và to_user. ID lời mời là chuỗi số
nguyên dương int64; chỉ người nhận được accept/reject. Người gửi không tự chấp nhận.
Yêu cầu không tự hết hạn hoặc bị hủy khi logout. Một cặp chỉ có một yêu cầu pending;
gửi trùng/giao nhau nhận ALREADY_REQUESTED. Đã là bạn nhận ALREADY_FRIENDS.
Giới hạn truy vấn đếm union các yêu cầu pending của hai người: đạt 50 thì từ chối
yêu cầu mới bằng LIMIT_EXCEEDED, do đó mỗi user có tối đa 50 pending.

PRIVATE_MESSAGE kiểm tra hai người là bạn trong SQLite, không phụ thuộc online
hoặc chat đang mở. text UTF-8 1..4096 byte, không chỉ gồm whitespace ASCII.
Sender lấy từ phiên server; sender_id/user_id trong payload không thay đổi actor.
Chưa kết bạn trả NOT_FRIENDS, tự gửi trả SELF_TARGET, tham số sai trả INVALID_REQUEST.
Sau commit server mới trả RESPONSE và phát tin. Người nhận offline sẽ đọc qua
CHAT_HISTORY sau login; không phát lại event cũ khi reconnect.

| Event | Đích | Payload |
|---|---|---|
| FRIEND_REQUESTED | Người nhận đang online | FriendRequest |
| FRIEND_ACCEPTED | Hai bên đang online | friend_request_id, users: User[2] |
| FRIEND_REJECTED | Hai bên đang online | friend_request_id, users: User[2] |
| PRIVATE_MESSAGE | Hai bên đang online, gồm sender | message_id, history_id, activity_id, conversation_id, sender: User, recipient: User, text, sent_at |
| CHAT_READ | Chỉ chính người đọc đang online | peer_user_id, read_through |

last_message_ids ánh xạ user_id của từng bạn trong trang tới history_id mới nhất
của cặp reader/peer, hoặc "0" khi chưa có tin. Các ID là chuỗi số nguyên int64;
GUI so sánh bằng BigInt giảm dần để xếp cuộc trò chuyện theo tin mới nhất, không
phụ thuộc timestamp hoặc trang lịch sử đã mở. Event PRIVATE_MESSAGE mang cùng
history_id để cập nhật ngay khi gửi/nhận; refresh giữ giá trị lớn hơn nếu có tin mới
đến trong lúc tải danh sách. Người chưa có tin xếp sau, theo username.

conversations ánh xạ mỗi peer trong trang tới {last_message, read_through, activity_id}.
last_message là null khi chưa có tin, hoặc {history_id, sender_id, text}; text
là tối đa 120 ký tự đầu để 50 preview, kể cả control character cần escape, vẫn
vừa frame 64 KiB. read_through là chuỗi int64 >= 0, mặc định "0". GUI in đậm khi
tin cuối là tin nhận và history_id > read_through; tin mình gửi có tiền tố Bạn:.
activity_id là chuỗi số nguyên int64 tăng chung giữa tin riêng và tin nhóm,
dùng xếp thứ tự tab Tất cả; history_id vẫn dùng phân trang/đọc trong từng loại tin.

CHAT_MARK_READ dùng history_id nguyên dương int64 của một tin trong cặp actor/peer,
không được tự gán reader bằng payload. Sai định dạng trả INVALID_REQUEST; không có
tin hoặc thuộc cặp khác trả NOT_FOUND. Cursor tăng đơn điệu bằng max(current, new),
lệnh lặp/đọc cũ an toàn. Chỉ sau commit mới ack/phát CHAT_READ cho actor. Peer không
nhận read receipt. CHAT_HISTORY không tự ghi cursor; GUI chỉ mark khi tin mới nhất
thật sự hiển thị, app đang foreground và không bị danh sách mobile/dialog che.

Friend list trả tối đa 50 user/trang theo user_id tăng dần; dùng next_after_user_id
cho trang kế tiếp. Danh sách không chứa cờ online; đối chiếu snapshot LOGIN/ONLINE_LIST
và USER_ONLINE/USER_OFFLINE. Chat chưa có tin vẫn nằm trong danh sách bạn bè.

StoredMessage gồm history_id, message_id, conversation_id, sender: User, text, sent_at.
Lịch sử chỉ truy vấn cặp reader/peer, reader lấy từ phiên đã xác thực. Không có tin
giữa hai người trả mảng rỗng; không đọc được tin peer gửi cho người thứ ba.
Peer không tồn tại trả NOT_FOUND. before là chuỗi số nguyên dương int64, lấy các
history_id nhỏ hơn cursor. Mỗi trang tối đa 20 tin và 48000 byte JSON dữ liệu tin,
theo thứ tự cũ → mới, luôn dưới frame 64 KiB. next_before là ID tin cũ nhất nếu còn
trang trước, null nếu hết. Tin mới không làm thay đổi trang cũ. message_id ngẫu nhiên
do SQLite cấp; conversation_id mới là dm_ + ID quan hệ bạn bè, ổn định qua restart.

Worker SQLite xử lý tuần tự, tối đa 32 công việc gồm cả kết quả chờ lấy; đầy trả
LIMIT_EXCEEDED. Lỗi ghi trả INTERNAL_ERROR và không phát sự kiện. Phản hồi/sự kiện
nghiệp vụ giữ thứ tự trong lúc đợi commit; PING/ECHO vẫn trả trực tiếp. Snapshot
connection_id ngăn sự kiện của công việc cũ rơi vào phiên mới; phiên mới đọc trạng
thái từ SQLite. Xem [HISTORY.md](HISTORY.md).

## 7. Nhóm — M3

Điều kiện chung: đã đăng nhập. Group ID không phải quyền truy cập; mỗi request
phải kiểm tra user có thuộc nhóm hoặc có sở hữu lời mời liên quan hay không.

| Request | Payload bắt buộc | Result | Lỗi nghiệp vụ chính |
|---|---|---|---|
| GROUP_CREATE | name | group: GroupSummary | LIMIT_EXCEEDED |
| GROUP_LIST | `{}` | groups: GroupSummary[] | — |
| GROUP_MEMBERS | group_id | group: Group, members: Member[], invites: PendingInvite[] | NOT_FOUND, FORBIDDEN |
| GROUP_INVITE | group_id, target_user_id | invite_id, group: Group, invited_by: User | NOT_FOUND, FORBIDDEN, NOT_FRIENDS, ALREADY_MEMBER, ALREADY_INVITED, LIMIT_EXCEEDED |
| GROUP_INVITES | `{}` | invites: GroupInvite[] (chỉ pending gửi tới actor) | — |
| GROUP_INVITE_ACCEPT | invite_id | group: GroupSummary | NOT_FOUND, FORBIDDEN, ALREADY_MEMBER, INVALID_STATE, LIMIT_EXCEEDED |
| GROUP_INVITE_REJECT | invite_id | `{}` | NOT_FOUND, FORBIDDEN |
| GROUP_LEAVE | group_id | `{}` | NOT_FOUND, FORBIDDEN |
| GROUP_MESSAGE | group_id, text | message_id, accepted_at | NOT_FOUND, FORBIDDEN |
| GROUP_HISTORY | group_id, before tùy chọn | group: Group, messages: GroupStoredMessage[], next_before hoặc null | NOT_FOUND, FORBIDDEN |
| GROUP_MARK_READ | group_id, history_id | group_id, read_through | NOT_FOUND, FORBIDDEN |

GroupSummary bổ sung vào Group: activity_id, read_through (chuỗi int64 >= 0),
last_message null hoặc {history_id, sender: User, text tối đa 120 ký tự}.
GroupInvite = {invite_id, group: Group, invited_by: User}; không chứa preview/lịch sử.
PendingInvite = {invite_id, target_user: User, invited_by: User}.
GroupStoredMessage = {group_id, history_id, message_id, sender: User, text, sent_at}.
Member = {user_id, username, join_order}; online lấy từ snapshot LOGIN/ONLINE_LIST
và USER_ONLINE/USER_OFFLINE, không lưu trong membership SQLite.

- name: UTF-8, 1..128 byte, không chỉ gồm whitespace ASCII; không bắt buộc duy nhất.
- text: cùng quy tắc với PRIVATE_MESSAGE.
- Group list sắp theo thứ tự actor tham gia; member list theo join_order.
- Tối đa 128 nhóm/server, 16 nhóm/user, 20 thành viên/nhóm. Đếm hợp pending
  thuộc nhóm hoặc gửi tới target: đạt 32 thì từ chối mời mới, nên mỗi nhóm và mỗi
  target có tối đa 32 pending. Kiểm tra lại nhóm/user/thành viên lúc chấp nhận.
- Người tạo được thêm vào nhóm ngay; GROUP_CREATE chỉ cần RESPONSE, không phát
  GROUP_MEMBER_JOINED cho thao tác tạo.
- Chỉ được mời bạn bè của actor, gồm cả người offline. Lời mời lưu qua restart,
  không hết hạn 60 giây hoặc bị hủy khi offline. Mỗi cặp nhóm/người nhận chỉ một pending.
- Lời mời đóng sau accept/reject; hủy khi người mời rời hoặc nhóm bị xóa.
- GROUP_LIST trả nhóm user đang tham gia; không trả toàn bộ nhóm trên server.
- Chỉ thành viên hiện tại được đọc/gửi/mời/xem thành viên/đánh dấu đọc. Có thể
  đọc cả tin trước khi tham gia. GROUP_HISTORY phân trang như CHAT_HISTORY:
  before nguyên dương int64, tối đa 20 tin và 48000 byte dữ liệu tin, thứ tự cũ → mới.
- GROUP_MARK_READ xác minh tin thuộc nhóm, cursor tăng đơn điệu và chỉ áp cho actor.
  GROUP_HISTORY không tự đánh dấu đọc. Tin và cursor chỉ ack sau commit SQLite.

| Event | Người nhận | Payload |
|---|---|---|
| GROUP_INVITED | Người được mời | invite_id, group: Group, invited_by: User |
| GROUP_INVITE_CLOSED | Người mời và người nhận còn online | invite_id, group_id, reason |
| GROUP_MEMBER_JOINED | Thành viên online sau khi thêm, gồm người mới | group: Group, user: User, members: Member[] |
| GROUP_MEMBER_LEFT | Thành viên online còn lại và người rời nếu còn kết nối | group_id, group: Group hoặc null, user: User, members: Member[] còn lại |
| GROUP_MESSAGE | Thành viên online tại lúc xử lý, gồm người gửi | group_id, message_id, history_id, activity_id, sender: User, text, sent_at |
| GROUP_READ | Chỉ actor đang online | group_id, read_through |

GROUP_INVITE_CLOSED reason: `accepted`, `rejected`, `inviter_left`,
`group_deleted`. Khi chấp nhận, trả RESPONSE,
phát GROUP_INVITE_CLOSED cho hai bên, rồi GROUP_MEMBER_JOINED cho nhóm.

Khi rời nhóm, server xóa membership, chọn lại owner nếu cần rồi mới phát
GROUP_MEMBER_LEFT. Người cuối rời xóa nhóm và toàn bộ lịch sử, event có group null.
Không có event GROUP_DELETED
riêng vì lúc đó không còn thành viên; các lời mời liên quan được đóng với reason group_deleted.

Offline không phát GROUP_MEMBER_LEFT. Client cập nhật cờ online từ USER_OFFLINE;
Chủ nhóm offline giữ nguyên quyền. Chủ nhóm rời chuyển owner cho thành viên có
join_order nhỏ nhất còn lại, kể cả người đó offline.

Tin được xử lý trước GROUP_LEAVE có thể đã nằm trong hàng đợi người rời;
tin được xử lý sau GROUP_LEAVE không được đưa vào hàng đợi đó.

## 8. Mã lỗi

| Code | Ý nghĩa | Mốc |
|---|---|---|
| INVALID_JSON | JSON/UTF-8/số/nesting không hợp lệ, không đọc được request_id an toàn | M0 |
| INVALID_REQUEST | Envelope hoặc trường tham số sai kiểu/thiếu/vượt giới hạn | M0; tham số nghiệp vụ ở các mốc sau |
| UNKNOWN_TYPE | Không có tên thao tác trong giao thức | M0 |
| NOT_IMPLEMENTED | Có đặc tả nhưng chưa có implementation ở mốc hiện tại | M0 |
| RESPONSE_TOO_LARGE | Phản hồi vượt giới hạn frame | M0 |
| UNAUTHENTICATED | Thao tác yêu cầu đăng nhập | M1 |
| INVALID_CREDENTIALS | Tên hoặc mật khẩu không đúng | M1 |
| ALREADY_ONLINE | Tài khoản có phiên khác | M1 |
| ALREADY_AUTHENTICATED | Phiên hiện tại đã đăng nhập | M1 |
| AUTH_IN_PROGRESS | Worker đang xác thực phiên này | M1 |
| SELF_TARGET | Tự kết bạn hoặc tự gửi tin riêng | M2 |
| NOT_FRIENDS | Hai người chưa kết bạn, không được gửi tin riêng/mời nhóm | M2/M3 |
| ALREADY_FRIENDS | Hai người đã là bạn bè | M2 |
| ALREADY_REQUESTED | Cặp đã có một yêu cầu kết bạn pending | M2 |
| NOT_FOUND | ID không tồn tại hoặc đã bị dọn | M2/M3 |
| FORBIDDEN | Không có quyền trên chat/nhóm/lời mời | M2/M3 |
| INVALID_STATE | Thao tác không phù hợp trạng thái hiện tại | M2/M4 |
| ALREADY_MEMBER | Người được mời đã là thành viên | M3 |
| ALREADY_INVITED | Đã có lời mời chờ cho nhóm/người nhận | M3 |
| LIMIT_EXCEEDED | Đạt giới hạn hàng đợi xác thực hoặc nhóm/thành viên/lời mời | M1/M3 |
| INTERNAL_ERROR | Lỗi xử lý nội bộ; không trả chi tiết nhạy cảm | M1 trở đi |

Ở các mốc nghiệp vụ, kiểm tra theo thứ tự: parse → envelope → tên thao tác →
đã triển khai → xác thực → tham số → quyền/trạng thái → xử lý.
M1/M2/M3 đã chạy; PONG cho heartbeat M4 vẫn trả NOT_IMPLEMENTED.

## 9. Đồng thời, offline và reconnect

- Worker SQLite tuần tự hóa ghi; hai yêu cầu kết bạn giao nhau chỉ tạo một pending.
- Accept/reject lặp trả NOT_FOUND sau khi đã xử lý; không phát sự kiện hai lần.
- Nhiều bạn bè có thể gửi tin đồng thời, không phải kết thúc một cuộc chat để đổi người.
- Logout/FIN/reset phát USER_OFFLINE; quan hệ bạn bè, yêu cầu chờ và tin đã lưu vẫn giữ.
- Gửi tin ngay trước LOGOUT: công việc đã nhận được commit trước xác nhận và trước
  sự kiện offline cho peer. Kết nối logout chờ phản hồi đang pending trước khi đóng.
- Reconnect phải LOGIN lại, tải FRIEND_LIST/FRIEND_REQUESTS, GROUP_LIST/GROUP_INVITES,
  rồi CHAT_HISTORY/GROUP_HISTORY cho hội thoại được chọn. Không
  tự retry ghi khi chưa biết kết quả vì chưa có deduplication/exactly-once.
- Heartbeat cho mất mạng im lặng vẫn thuộc M4 chưa triển khai.
