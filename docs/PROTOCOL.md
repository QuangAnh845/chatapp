# Giao thức chat TCP — phiên bản 1

## 1. Phạm vi và trạng thái triển khai

Tài liệu này là hợp đồng giao tiếp cho sản phẩm cuối trong
[REQUIREMENTS.md](REQUIREMENTS.md). Mỗi thao tác được đánh dấu theo mốc:

- **M0, đã chạy:** kết nối, HELLO, client PING, ECHO, RESPONSE, ERROR và framing.
- **M1, đã chạy:** LOGIN, LOGOUT, ONLINE_LIST và sự kiện online/offline.
- **M2, đã chạy:** yêu cầu chat riêng, chấp nhận/từ chối, tin riêng, kết thúc.
- **M3, chưa làm:** nhóm, lời mời, thành viên và tin nhóm.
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
phân tích prefix hoặc tự tạo ID nghiệp vụ. ID tạm thời chỉ có ý nghĩa trong một
lần chạy server; timestamp dùng UTC ISO 8601, ví dụ `2026-12-10T04:00:00Z`.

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
    "stage": "private_chat",
    "max_payload_bytes": 65536,
    "implemented_operations": ["PING", "ECHO", "LOGIN", "LOGOUT", "ONLINE_LIST", "CHAT_REQUEST", "CHAT_ACCEPT", "CHAT_REJECT", "PRIVATE_MESSAGE", "CHAT_END", "CHAT_LIST", "CHAT_HISTORY"]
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
Member     = {user_id: string, username: string, online: bool, join_order: integer}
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
- M1 chưa có nhóm nên groups trong LOGIN luôn là `[]`. LOGOUT ngừng nhận lệnh mới;
  các frame gửi sau LOGOUT trong cùng batch không được xử lý.

| Event | Người nhận | Payload |
|---|---|---|
| USER_ONLINE | Các user đã đăng nhập khác | user: User |
| USER_OFFLINE | Các user đã đăng nhập khác | user_id, reason |

reason offline: `logout`, `connection_closed`, `socket_error`, `heartbeat_timeout`,
`slow_consumer`, `protocol_error`. Khi server chết, không bảo đảm phát được event;
client phải tự xử lý socket đóng/lỗi.

## 6. Chat riêng — M2

Điều kiện chung: đã đăng nhập; tối đa một chat đang hoạt động hoặc một yêu cầu
đang chờ cho mỗi user. Yêu cầu chờ giữ chỗ cả hai bên trong 60 giây.

| Request | Payload bắt buộc | Result | Lỗi nghiệp vụ chính |
|---|---|---|---|
| CHAT_REQUEST | target_user_id | chat_request_id, expires_at | SELF_TARGET, USER_OFFLINE, BUSY |
| CHAT_ACCEPT | chat_request_id | conversation_id | NOT_FOUND, FORBIDDEN, REQUEST_EXPIRED, INVALID_STATE |
| CHAT_REJECT | chat_request_id | `{}` | NOT_FOUND, FORBIDDEN, REQUEST_EXPIRED |
| PRIVATE_MESSAGE | conversation_id, text | message_id, accepted_at | NOT_FOUND, FORBIDDEN, INVALID_STATE |
| CHAT_END | conversation_id **hoặc** chat_request_id | `{}` | NOT_FOUND, FORBIDDEN, INVALID_STATE |

text là chuỗi UTF-8 1..4096 byte, không chỉ gồm các ký tự whitespace ASCII.
CHAT_END phải có đúng một trong hai ID. Với chat_request_id, chỉ người gửi được
hủy; người nhận dùng CHAT_REJECT. Với conversation_id, cả hai bên được kết thúc.

| Event | Người nhận | Payload |
|---|---|---|
| CHAT_REQUESTED | Người được mời | chat_request_id, from_user: User, expires_at |
| CHAT_REQUEST_CLOSED | Hai bên còn online | chat_request_id, reason |
| CHAT_STARTED | Hai bên | conversation_id, users: User[2] |
| PRIVATE_MESSAGE | Hai bên, gồm người gửi | conversation_id, message_id, sender: User, text, sent_at |
| CHAT_ENDED | Hai bên còn online | conversation_id, ended_by: user_id hoặc null, reason |

CHAT_REQUEST_CLOSED reason: `rejected`, `cancelled`, `expired` hoặc các reason offline.
CHAT_ENDED reason: `user_ended` hoặc các reason offline. ended_by là user thực hiện
hoặc bị ngắt; null chỉ khi không quy được cho một user cụ thể.

Thứ tự xử lý:

1. CHAT_REQUEST thành công: trả RESPONSE cho A, phát CHAT_REQUESTED cho B.
2. CHAT_ACCEPT thành công: trả RESPONSE cho B, phát CHAT_STARTED cho cả hai.
   Không phát CHAT_REQUEST_CLOSED cho lời mời đã chấp nhận.
3. PRIVATE_MESSAGE: kiểm tra phiên/quyền/trạng thái, cấp message_id, ghi SQLite
   trên worker; chỉ sau commit mới xếp RESPONSE rồi sự kiện tin cho cả hai.
   Lỗi ghi trả INTERNAL_ERROR và không phát tin. Người gửi hiển thị theo sự kiện.
4. CHAT_END: trả RESPONSE cho bên gọi rồi phát CHAT_ENDED hoặc CHAT_REQUEST_CLOSED.
5. Client `/switch` đợi CHAT_END thành công rồi mới gửi CHAT_REQUEST mới.

Khi đã hết hạn hoặc đã kết thúc, không phát lại sự kiện. Request lặp có thể nhận
REQUEST_EXPIRED nếu bản ghi hết hạn còn được giữ ngắn hạn, hoặc NOT_FOUND nếu đã dọn.
Implementation hiện dọn ngay khi hết hạn, nên trả NOT_FOUND. Thời hạn được kiểm
tra bằng steady clock trong vòng lặp mạng; expires_at UTC dùng cho hiển thị.
Server lưu tin nhắn riêng; không hỗ trợ gửi khi người nhận offline.

### Lịch sử riêng — đã triển khai

Đã đăng nhập mới dùng được. Reader luôn lấy từ phiên server, bỏ qua user_id/sender_id
do client thêm. Không cần chat đang hoạt động hoặc peer online để đọc tin đã lưu.

| Request | Payload | Result |
|---|---|---|
| CHAT_LIST | after_user_id tùy chọn | users: User[], next_after_user_id: string hoặc null |
| CHAT_HISTORY | peer_user_id, before tùy chọn | peer: User, messages: StoredMessage[], next_before: string hoặc null |

CHAT_LIST chỉ trả peer đã có tin gửi/nhận với chính reader; tối đa 50 peer/trang,
sắp theo user_id tăng dần. CHAT_HISTORY chỉ truy vấn cặp reader/peer, trả rỗng nếu
không có tin giữa hai người. Peer không tồn tại trả NOT_FOUND. Peer là chính mình,
ID sai kiểu/rỗng/quá 64 byte, cursor sai định dạng trả INVALID_REQUEST.

StoredMessage gồm history_id, message_id, conversation_id, sender: User, text, sent_at.
Mỗi trang tối đa 20 tin và khoảng 48 KB JSON dữ liệu tin, luôn dưới frame 64 KiB.
Tin trong trang theo thứ tự cũ → mới. before là chuỗi số nguyên dương int64,
loại bản ghi có history_id bằng hoặc lớn hơn cursor. next_before là ID cũ nhất
của trang nếu còn tin cũ hơn, null nếu đã hết. message_id có tiền tố ngẫu nhiên
mỗi lần chạy server để không trùng qua restart. Xem [HISTORY.md](HISTORY.md).

Worker lịch sử có tối đa 32 công việc gồm cả kết quả chờ lấy. Đầy trả LIMIT_EXCEEDED.
Vòng lặp mạng giữ thứ tự phản hồi/sự kiện nghiệp vụ khi chờ commit, kể cả khi
CHAT_END/LOGOUT đến ngay sau gửi tin; PING/ECHO vẫn trả trực tiếp. Đích phát sự kiện
được gắn với connection_id tại lúc xử lý, không chuyển sự kiện cũ sang phiên mới.

Ví dụ request gửi tin:

```json
{
  "version": 1,
  "type": "PRIVATE_MESSAGE",
  "request_id": "req-12",
  "payload": {"conversation_id": "c1", "text": "Chào Bob!"}
}
```

Ví dụ sự kiện server gửi cả hai bên:

```json
{
  "version": 1,
  "type": "PRIVATE_MESSAGE",
  "event_id": "ev-22",
  "payload": {
    "conversation_id": "c1",
    "message_id": "m1",
    "sender": {"user_id": "u1", "username": "alice"},
    "text": "Chào Bob!",
    "sent_at": "2026-12-10T04:00:00Z"
  }
}
```

## 7. Nhóm — M3

Điều kiện chung: đã đăng nhập. Group ID không phải quyền truy cập; mỗi request
phải kiểm tra user có thuộc nhóm hoặc có sở hữu lời mời liên quan hay không.

| Request | Payload bắt buộc | Result | Lỗi nghiệp vụ chính |
|---|---|---|---|
| GROUP_CREATE | name | group: Group | LIMIT_EXCEEDED |
| GROUP_LIST | `{}` | groups: Group[] | — |
| GROUP_MEMBERS | group_id | group: Group, members: Member[] | NOT_FOUND, FORBIDDEN |
| GROUP_INVITE | group_id, target_user_id | invite_id, expires_at | NOT_FOUND, FORBIDDEN, USER_OFFLINE, ALREADY_MEMBER, ALREADY_INVITED, LIMIT_EXCEEDED |
| GROUP_INVITE_ACCEPT | invite_id | group: Group | NOT_FOUND, FORBIDDEN, REQUEST_EXPIRED, ALREADY_MEMBER, LIMIT_EXCEEDED |
| GROUP_INVITE_REJECT | invite_id | `{}` | NOT_FOUND, FORBIDDEN, REQUEST_EXPIRED |
| GROUP_LEAVE | group_id | `{}` | NOT_FOUND, FORBIDDEN |
| GROUP_MESSAGE | group_id, text | message_id, accepted_at | NOT_FOUND, FORBIDDEN |

- name: UTF-8, 1..128 byte, không chỉ gồm whitespace ASCII; không bắt buộc duy nhất.
- text: cùng quy tắc với PRIVATE_MESSAGE.
- group/member list sắp theo ID và join_order tương ứng để kết quả ổn định.
- Tối đa 128 nhóm/server, 16 nhóm/user, 20 thành viên/nhóm, 32 lời mời đang chờ
  cho một người nhận. Kiểm tra lại giới hạn lúc chấp nhận, không chỉ lúc mời.
- Người tạo được thêm vào nhóm ngay; GROUP_CREATE chỉ cần RESPONSE, không phát
  GROUP_MEMBER_JOINED cho thao tác tạo.
- Lời mời hết hạn sau 60 giây. Mỗi cặp nhóm/người nhận chỉ có một lời mời chờ.
- Lời mời bị hủy khi một bên offline, người mời rời, người nhận đã vào hoặc nhóm bị xóa.
- GROUP_LIST trả nhóm user đang tham gia; không trả toàn bộ nhóm trên server.

| Event | Người nhận | Payload |
|---|---|---|
| GROUP_INVITED | Người được mời | invite_id, group: Group, invited_by: User, expires_at |
| GROUP_INVITE_CLOSED | Người mời và người nhận còn online | invite_id, group_id, reason |
| GROUP_MEMBER_JOINED | Thành viên online sau khi thêm, gồm người mới | group_id, member: Member, owner_id |
| GROUP_MEMBER_LEFT | Thành viên online còn lại và người rời nếu còn kết nối | group_id, user_id, owner_id: string hoặc null |
| GROUP_MESSAGE | Thành viên online tại lúc xử lý, gồm người gửi | group_id, message_id, sender: User, text, sent_at |

GROUP_INVITE_CLOSED reason: `accepted`, `rejected`, `expired`, `inviter_left`,
`group_deleted`, `already_member` hoặc reason offline. Khi chấp nhận, trả RESPONSE,
phát GROUP_INVITE_CLOSED cho hai bên, rồi GROUP_MEMBER_JOINED cho nhóm.

Khi rời nhóm, server xóa membership, chọn lại owner nếu cần rồi mới phát
GROUP_MEMBER_LEFT. Nhóm rỗng có owner_id null và được xóa. Không có event GROUP_DELETED
riêng vì lúc đó không còn thành viên; các lời mời liên quan được đóng với reason group_deleted.

Offline không phát GROUP_MEMBER_LEFT. Client cập nhật cờ online từ USER_OFFLINE;
GROUP_MEMBERS luôn trả snapshot cờ online hiện tại. Chủ nhóm offline giữ nguyên quyền.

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
| USER_OFFLINE | Người nhận không online ở thời điểm xử lý | M2/M3 |
| SELF_TARGET | Tự mời chat riêng | M2 |
| BUSY | Một bên đang có chat/yêu cầu chờ khác | M2 |
| NOT_FOUND | ID không tồn tại hoặc đã bị dọn | M2/M3 |
| FORBIDDEN | Không có quyền trên chat/nhóm/lời mời | M2/M3 |
| INVALID_STATE | Thao tác không phù hợp trạng thái hiện tại | M2/M4 |
| REQUEST_EXPIRED | Yêu cầu/lời mời đã quá hạn | M2/M3 |
| ALREADY_MEMBER | Người được mời đã là thành viên | M3 |
| ALREADY_INVITED | Đã có lời mời chờ cho nhóm/người nhận | M3 |
| LIMIT_EXCEEDED | Đạt giới hạn hàng đợi xác thực hoặc nhóm/thành viên/lời mời | M1/M3 |
| INTERNAL_ERROR | Lỗi xử lý nội bộ; không trả chi tiết nhạy cảm | M1 trở đi |

Ở các mốc nghiệp vụ, kiểm tra theo thứ tự: parse → envelope → tên thao tác →
đã triển khai → xác thực → tham số → quyền/trạng thái → xử lý.
M1/M2 đã chạy; thao tác chat nhóm M3 và heartbeat M4 vẫn trả NOT_IMPLEMENTED.

## 9. Tình huống đồng thời và kết nối lại

Luồng mạng tuần tự hóa việc thay đổi trạng thái. Thao tác nào được xử lý trước
quyết định kết quả; không dùng timestamp do client gửi để phân xử.

- Peer offline trước khi xử lý CHAT_REQUEST: USER_OFFLINE.
- Peer offline sau khi chat đã mở: CHAT_ENDED và USER_OFFLINE.
- Hai bên cùng kết thúc: thay đổi trạng thái một lần; lệnh sau NOT_FOUND/INVALID_STATE.
- User rời nhóm trước khi tin nhóm được xử lý: không được gửi hoặc nhận tin đó.
- Socket đóng khi response đã xếp hàng: kết quả có thể không tới client.
- Worker login trả muộn: chỉ áp dụng nếu cùng connection_id còn tồn tại và đang chờ auth.
- Reconnect là phiên mới: phải LOGIN lại, không khôi phục phiên chat đang hoạt động
  hoặc replay event; dùng CHAT_LIST/CHAT_HISTORY để đọc tin đã lưu.

Không cam kết giao đúng một lần khi đứt mạng. Nếu cần trạng thái delivered/read
hoặc retry an toàn trong tương lai, phải bổ sung ACK và deduplication riêng.
