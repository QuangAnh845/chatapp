# Kiểm thử và nghiệm thu M1/M2

## 1. Phạm vi hiện tại

M0 và M1: TCP framing, tài khoản, đăng nhập, quản lý phiên, logout và danh sách
online; M2 bổ sung chat riêng, lời mời, kết thúc và chuyển người chat.
Chat nhóm, heartbeat, demo hai máy và đo tải chat cuối cùng chưa được nghiệm thu.

Chạy từ Ubuntu/WSL2 sau khi build:

```bash
ctest --test-dir build --output-on-failure
```

Các bài tích hợp tự tạo database tạm, chọn cổng khả dụng và dọn tiến trình sau
khi chạy. Không ghi vào database demo và không cần server đang mở sẵn.

## 2. Các bài tự động

| Bộ CTest | Bằng chứng |
|---|---|
| framing | Header big-endian; tất cả điểm tách header/body; nhiều frame một lần đọc; Unicode; frame tối đa và độ dài sai; envelope JSON |
| tcp_integration | 12 tình huống TCP thật: partial/coalesced frame, JSON/UTF-8 lỗi, số overflow/nesting, EOF, half-close, client chậm, CLI và 20 client x 25 ECHO |
| accounts | Argon2id, salt riêng, mật khẩu đúng/sai, giới hạn byte, không truncate NUL, username phân biệt hoa/thường, không ghi đè tài khoản |
| seed_users_integration | 6 tình huống SQLite thật: seed mới/lặp, bổ sung thiếu, rollback, uniqueness, đường dẫn mặc định và lỗi |
| sessions | Chuyển trạng thái, trùng tài khoản, loại chính mình khỏi online, close nhiều lần, connection_id cũ không chiếm phiên mới |
| auth_worker | Chỉ nhận tối đa 32 công việc gồm cả kết quả chờ lấy; nhận đủ từng kết quả qua pipe; lấy kết quả giải phóng chỗ; lỗi database startup được truyền về |
| authentication | 11 tình huống TCP/pseudo-terminal bên dưới |
| private_chat | Quyền chấp nhận/từ chối, một chat/lời mời mỗi người, hết hạn ở mốc 60 giây bằng đồng hồ truyền vào, dọn đúng một lần khi ngắt |
| private_chat_integration | 8 tình huống TCP/CLI: tin hai chiều UTF-8 và không lộ người ngoài; hủy/từ chối/quyền; lời mời đua nhau/BUSY; kết thúc/chuyển chat; đầu vào và 4096 byte; reset/logout; ngắt lúc chờ; lệnh terminal thật |
| history_integration | 7 tình huống: lưu qua logout/restart và ID không trùng; phân trang với UTF-8/control characters; chống đọc/giả reader; PING khi database bận và thứ tự tin/kết thúc; lỗi ghi không ack/phát tin; giới hạn 32 công việc; ghi trước logout và phiên mới không nhận sự kiện cũ |

Các tình huống của `authentication`:

1. Sai mật khẩu/username nhận cùng INVALID_CREDENTIALS; đăng nhập đúng nhận
   user không chứa hash/mật khẩu; đăng nhập lại cùng phiên bị từ chối.
2. LOGIN thiếu hoặc sai kiểu trường, username/password sai định dạng;
   LOGOUT trước đăng nhập nhận UNAUTHENTICATED.
3. Hai kết nối đua đăng nhập cùng tài khoản: một thành công, một ALREADY_ONLINE;
   sau logout, kết nối còn lại đăng nhập được.
4. Hai LOGIN trong cùng batch: request sau AUTH_IN_PROGRESS; PING vẫn trả lời
   khi worker xác thực chưa hoàn tất.
5. Client reset khi LOGIN đang chờ: kết quả cũ không áp vào kết nối mới.
6. Snapshot online loại chính mình, sắp theo username; USER_ONLINE và USER_OFFLINE
   đúng payload; kết nối chưa đăng nhập không được nhận presence.
7. TCP reset sau login phát offline và giải phóng tài khoản để đăng nhập lại.
8. LOGOUT rồi gửi LOGIN trong cùng batch: chỉ LOGOUT được xử lý, tài khoản mới
   không bị giữ bởi request sau logout.
9. Client thật trên pseudo-terminal: tắt ECHO khi nhập mật khẩu, không lộ mật khẩu
   trong output, khôi phục ECHO rồi logout với exit code 0.
10. Ctrl+C tại dòng mật khẩu: client thoát bình thường và khôi phục ECHO.
11. Server đóng tại dòng mật khẩu: client báo mất kết nối, thoát code 1 và
    khôi phục ECHO.

Kiểm thử còn kiểm tra log server không có mật khẩu demo hoặc hash Argon2id.
Số ECHO của bài transport chỉ chứng minh routing/đồng thời, không thay thế
nghiệm thu tải chat 20 client x 5 tin/giây x 60 giây trong yêu cầu sản phẩm cuối.

## 3. Chạy thử bằng hai client

Từ thư mục repo, chạy `./build/seed_users`, rồi mở server:

```bash
./build/chat_server 127.0.0.1 5555 data/chatapp.sqlite3
```

Ở hai terminal khác chạy `./build/chat_client 127.0.0.1 5555`:

1. Client A dùng `/login alice`, nhập mật khẩu demo `Chatapp123!` ở dòng riêng.
2. Client B dùng `/login bob`, cùng mật khẩu demo. A nhận USER_ONLINE.
3. A dùng `/online`: có bob và không có alice; B dùng `/online`: có alice.
4. Mở client C, thử đăng nhập alice: nhận ALREADY_ONLINE.
5. B dùng `/logout`: B thoát code 0, A nhận USER_OFFLINE với reason logout.
6. A dùng `/logout`; C thử alice lại: đăng nhập thành công.

Client đang in JSON để quan sát request/result/event. Đợi phản hồi LOGIN trước
khi gửi `/online`; không giả định LOGIN hoàn thành ngay khi gửi xong.

## 4. Chạy thử chat riêng

1. Đăng nhập Alice, Bob và Charlie ở ba client khác nhau.
2. Alice dùng `/chat bob`; Bob dùng `/accept`, cả hai nhận CHAT_STARTED.
3. Alice dùng `/msg Chào Bob!`; Bob trả lời bằng `/msg Chào Alice!`.
   Charlie không nhận các tin này. Lời mời khác đến người đang bận trả BUSY.
4. Alice dùng `/switch charlie`: Bob nhận CHAT_ENDED; Charlie nhận lời mời.
   Charlie dùng `/accept`, rồi gửi tin hai chiều với Alice.
5. Charlie dùng `/end`: cả hai vẫn online và có thể nhận lời mời mới.
6. Thử lại rồi đóng client Charlie: Alice nhận CHAT_ENDED trước USER_OFFLINE.
7. Thử lời mời bị từ chối, bị hủy, hoặc chờ 60 giây để nhận expired.

Có thể thay một client terminal bằng GUI; xem [UI.md](UI.md). Tin riêng lưu SQLite,
đọc lại sau đăng nhập bằng CHAT_LIST/CHAT_HISTORY. Không hỗ trợ gửi tin offline.

## 5. Chưa nghiệm thu

- FR-09 trở đi: nhóm và lời mời nhóm.
- Mất mạng im lặng: cần heartbeat ở M4. M1 xử lý FIN, reset và các lỗi socket đã phát hiện.
- Hai máy khác nhau trong LAN, firewall và chế độ mạng WSL2.
- Hiệu năng, độ trễ và tải của tính năng chat thực tế.

Mốc kế tiếp là M3: nhóm, lời mời nhóm, thành viên và tin nhóm.

## 6. Kiểm thử GUI bổ sung

Giao diện React có 6 Node test cho bridge/framing và 11 browser test dùng
server C++/SQLite thật. Các luồng gồm login/online/logout, hai user, ghi chú,
mobile, lỗi đăng nhập, phiên trùng, mất kết nối, giới hạn UTF-8/XSS và độ tương
phản của tab được chọn khi hệ điều hành dùng giao diện tối/sáng.
Ba browser test bổ sung kiểm tra chat riêng trên desktop/mobile: mời, nhận lời,
nhắn hai chiều, BUSY, không lộ tin cho người ngoài, kết thúc/chuyển chat, bản nháp
riêng, từ chối/hủy và đóng tab. Hướng dẫn và phạm vi tại [UI.md](UI.md).
Các yêu cầu chat nhóm chưa hoàn thành.

Một browser test kiểm tra danh sách chat offline: vẫn hiện ở Tất cả sau cập nhật
online, reload và đăng nhập lại; ẩn ở Online; danh sách tách theo tài khoản;
khi peer online lại cập nhật đúng một dòng. Một browser test khác gửi 22 tin,
kiểm tra tải lại lịch sử qua reload/login và trên context mới không có localStorage,
phân trang, thứ tự/không trùng, đúng người gửi/người nhận và tách dữ liệu tài khoản.
