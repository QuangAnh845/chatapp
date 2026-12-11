# Lưu lịch sử chat riêng

Tin nhắn mới được lưu vào `data/chatapp.sqlite3` (hoặc đường dẫn truyền vào
`chat_server`). Khi server khởi động, bảng/index mới được thêm bằng
`CREATE TABLE/INDEX IF NOT EXISTS`; giữ nguyên bảng `users`, ID và mật khẩu.
Không cần seed lại, không xóa database để cập nhật. Các tin cũ trước tính năng
này chỉ từng có trong RAM nên không thể khôi phục.

## Cách sử dụng

Chạy server mới rồi mở GUI, gửi tin giữa Alice và Bob. Logout hoặc tải lại,
đăng nhập cùng tài khoản, chọn người đã chat trong **Tất cả** để đọc lại. Người
kia offline vẫn xem được. **Xem tin nhắn cũ hơn** tải trang tiếp theo.
Trình duyệt khác cũng đọc cùng lịch sử từ server. Sau khi kết bạn, hai người gửi
trực tiếp kể cả khi người kia offline; không mời chat lại hoặc kết thúc chat khi đổi người.

Client terminal dùng `/chats` để lấy user_id, `/history <user_id>` để đọc trang
mới nhất và `/history <user_id> <next_before>` để đọc trang trước. `/chats <next_after_user_id>`
đọc thêm liên hệ nếu có nhiều hơn 50 người.

Ghi chú cá nhân dùng ECHO vẫn chỉ lưu trong RAM của phiên trình duyệt.
Bạn bè chưa có tin nhắn vẫn được lưu trong SQLite và hiện ở Tất cả trên trình duyệt mới.
Khi nâng cấp, các cặp có tin riêng cũ tự trở thành bạn bè; không xóa tài khoản/lịch sử.

## Schema

Bảng `private_messages`:

| Cột | Mục đích |
|---|---|
| seq | INTEGER PRIMARY KEY AUTOINCREMENT, thứ tự/cursor lịch sử |
| message_id | TEXT UNIQUE, pm_ + 128 bit ngẫu nhiên do SQLite cấp |
| conversation_id | dm_ + ID quan hệ bạn bè; giữ nguyên giá trị của tin cũ |
| sender_id, recipient_id | Khóa ngoại tới users.id; hai người khác nhau |
| text | Văn bản UTF-8, 1..4096 byte |
| sent_at | Thời điểm server nhận yêu cầu, UTC ISO 8601 |

Index theo (sender_id, recipient_id, seq) và chiều ngược lại phục vụ lịch sử.
Các truy vấn dùng prepared statements và bind tham số. Reader lấy từ phiên đã
xác thực; mỗi truy vấn chỉ đọc tin giữa reader và peer. Lịch sử không chứa hash/mật khẩu.
Không tự giới hạn thời gian lưu hoặc xóa tin trong phạm vi tính năng này.

## Luồng ghi và I/O

Vòng lặp `poll()` kiểm tra phiên và gửi công việc tới worker qua hàng đợi
giới hạn 32 công việc, gồm cả kết quả chờ lấy. Worker kiểm tra quan hệ bạn bè,
không kiểm tra peer phải online. Worker giữ
kết nối SQLite riêng, ghi bằng WAL với synchronous=FULL và báo kết quả bằng pipe
nonblocking. Chỉ sau commit, server mới trả thành công và phát sự kiện tin nhắn.
Lỗi ghi không phát tin và trả INTERNAL_ERROR; đầy hàng đợi trả LIMIT_EXCEEDED.
busy_timeout là 2 giây; network loop vẫn nhận socket và trả PING/ECHO trong lúc chờ.

Hàng đợi phát giữ thứ tự tin/offline khi một lệnh đến lúc đang ghi.
Sự kiện gắn connection_id để không chuyển dữ liệu của phiên cũ sang phiên đăng
nhập mới. Kết quả đọc đến sau logout bị bỏ ở GUI. Worker drain công việc đã nhận
khi shutdown bình thường; server chết giữa commit và ack có thể đã lưu tin dù
client chưa thấy xác nhận. Không tự retry và không bảo đảm exactly-once.

Mỗi trang lịch sử tối đa 20 tin, giảm số tin khi JSON vượt 48 KB để giữ frame
dưới 64 KiB, kể cả văn bản cần escape. Cursor theo seq giữ trang ổn định khi có tin mới.

## Kiểm tra

`ctest --test-dir build -R history --output-on-failure` kiểm tra lưu qua restart,
phân quyền, cursor/byte, lỗi commit, không chặn PING, giới hạn hàng đợi và logout.

## Quan hệ bạn bè

Kết bạn dùng bảng friendships và friend_requests cùng database.
Chỉ người nhận được chấp nhận/từ chối, giao nhau/trùng chỉ có một pending. Yêu cầu
không tự hết hạn, tối đa 50 pending liên quan mỗi user. Schema migration friends_v1
chuyển các cặp đã có tin cũ thành bạn bè đúng một lần trong transaction. Bộ
`friends_integration` kiểm tra quyền, offline, lưu qua restart và chuyển dữ liệu cũ.
Browser test trong `ui/e2e/friends.spec.ts` kiểm tra reload và trình duyệt mới,
22 tin/phân trang, người gửi/người nhận và tách tài khoản.

## Preview và trạng thái đọc

FRIEND_LIST/CHAT_LIST trả preview tin gần nhất (tối đa 120 ký tự) cho từng bạn,
gồm history_id, sender_id và text; chưa có tin thì last_message là null. Cursor
read_through lấy từ bảng conversation_reads(reader_id, peer_id, last_read_seq),
khóa chính theo cặp reader/peer. Bảng tự thêm khi nâng cấp; dữ liệu cũ mặc định
cursor 0 cho đến khi người dùng xem lại. Tài khoản và tin nhắn được giữ nguyên.

CHAT_MARK_READ chỉ cập nhật cursor của actor đã xác thực, xác nhận history_id thuộc
đúng cặp và không cho giảm cursor hoặc đặt cursor cho tin tương lai/cặp khác.
Sự kiện CHAT_READ chỉ gửi chính người đọc, không phải read receipt cho peer.
Đọc lịch sử bằng CHAT_HISTORY không tự đánh dấu đọc, vì client có thể tải nền.
GUI gửi đánh dấu riêng khi tin mới nhất đang hiển thị trong hội thoại được xem.

## Tin nhóm và thứ tự hoạt động

Tin nhóm dùng group_messages với seq riêng; cursor nằm trong group_members.
GROUP_HISTORY/GROUP_MARK_READ chỉ dành cho thành viên hiện tại, gồm cả lịch sử
trước khi tham gia. Người cuối cùng rời xóa nhóm và lịch sử nhóm.

message_activity cấp ID tăng chung cho mỗi tin riêng hoặc nhóm trong cùng
transaction ghi tin. FRIEND_LIST/CHAT_LIST và GROUP_LIST trả activity_id để GUI
xếp thứ tự chung mà không phụ thuộc đồng hồ; history_id vẫn dùng phân trang/đọc.
Migration group_activity_v1 bổ sung hoạt động của tin riêng cũ đúng một lần theo seq,
giữ nguyên tài khoản, quan hệ, tin và cursor đọc. Xem [GROUPS.md](GROUPS.md).
