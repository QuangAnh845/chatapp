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
Trình duyệt khác cũng đọc cùng lịch sử từ server. Lời mời và phiên chat đang
hoạt động vẫn kết thúc khi logout/restart; gửi tin tiếp cần mời và chấp nhận lại.

Client terminal dùng `/chats` để lấy user_id, `/history <user_id>` để đọc trang
mới nhất và `/history <user_id> <next_before>` để đọc trang trước. `/chats <next_after_user_id>`
đọc thêm liên hệ nếu có nhiều hơn 50 người.

Ghi chú cá nhân dùng ECHO vẫn chỉ lưu trong RAM của phiên trình duyệt.
Chat chưa có tin nhắn chỉ nhớ liên hệ trong localStorage của trình duyệt cũ.

## Schema

Bảng `private_messages`:

| Cột | Mục đích |
|---|---|
| seq | INTEGER PRIMARY KEY AUTOINCREMENT, thứ tự/cursor lịch sử |
| message_id | TEXT UNIQUE, tiền tố ngẫu nhiên mỗi lần chạy + bộ đếm |
| conversation_id | ID phiên chat đã gửi tin; không dùng làm quyền đọc lịch sử |
| sender_id, recipient_id | Khóa ngoại tới users.id; hai người khác nhau |
| text | Văn bản UTF-8, 1..4096 byte |
| sent_at | Thời điểm server nhận yêu cầu, UTC ISO 8601 |

Index theo (sender_id, recipient_id, seq) và chiều ngược lại phục vụ lịch sử.
Các truy vấn dùng prepared statements và bind tham số. Reader lấy từ phiên đã
xác thực; mỗi truy vấn chỉ đọc tin giữa reader và peer. Lịch sử không chứa hash/mật khẩu.
Không tự giới hạn thời gian lưu hoặc xóa tin trong phạm vi tính năng này.

## Luồng ghi và I/O

Vòng lặp `poll()` kiểm tra quyền/chat và tạo message_id, gửi công việc tới worker
lịch sử qua hàng đợi giới hạn 32 công việc, gồm cả kết quả chờ lấy. Worker giữ
kết nối SQLite riêng, ghi bằng WAL với synchronous=FULL và báo kết quả bằng pipe
nonblocking. Chỉ sau commit, server mới trả thành công và phát sự kiện tin nhắn.
Lỗi ghi không phát tin và trả INTERNAL_ERROR; đầy hàng đợi trả LIMIT_EXCEEDED.
busy_timeout là 2 giây; network loop vẫn nhận socket và trả PING/ECHO trong lúc chờ.

Hàng đợi phát giữ thứ tự tin/kết thúc/offline khi một lệnh đến lúc đang ghi.
Sự kiện gắn connection_id để không chuyển dữ liệu của phiên cũ sang phiên đăng
nhập mới. Kết quả đọc đến sau logout bị bỏ ở GUI. Worker drain công việc đã nhận
khi shutdown bình thường; server chết giữa commit và ack có thể đã lưu tin dù
client chưa thấy xác nhận. Không tự retry và không bảo đảm exactly-once.

Mỗi trang lịch sử tối đa 20 tin, giảm số tin khi JSON vượt 48 KB để giữ frame
dưới 64 KiB, kể cả văn bản cần escape. Cursor theo seq giữ trang ổn định khi có tin mới.

## Kiểm tra

`ctest --test-dir build -R history --output-on-failure` kiểm tra lưu qua restart,
phân quyền, cursor/byte, lỗi commit, không chặn PING, giới hạn hàng đợi và logout.
Browser test trong `ui/e2e/private-chat.spec.ts` kiểm tra reload và trình duyệt mới,
22 tin/phân trang, người gửi/người nhận và tách tài khoản.
