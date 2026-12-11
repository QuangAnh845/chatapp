# Kiểm thử và nghiệm thu M1/M2/M3

## 1. Phạm vi hiện tại

M0 và M1: TCP framing, tài khoản, đăng nhập, quản lý phiên, logout và danh sách
online; M2 là tìm username, kết bạn, tin riêng online/offline và lịch sử SQLite.
M3 có nhóm, lời mời offline, thành viên, chuyển chủ nhóm, lịch sử và cursor đọc.
Heartbeat, demo hai máy và đo tải chat cuối cùng chưa được nghiệm thu.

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
| friends_integration | 10 tình huống TCP/CLI: tìm username offline; yêu cầu và bạn bè qua restart; quyền/không phải bạn; yêu cầu giao nhau và nhiều bạn; đầu vào/xóa API mời chat cũ; chuyển lịch sử cũ; CLI nhắn offline; metadata tin gần nhất; preview và cursor đọc qua restart/không giảm/không giả reader/không đọc cặp khác; 50 preview với control character vẫn dưới frame 64 KiB |
| history_integration | 7 tình huống: lưu qua logout/restart và ID không trùng; phân trang với UTF-8/control characters; chống đọc/giả reader; PING khi database bận và thứ tự tin/kết thúc; lỗi ghi không ack/phát tin; giới hạn 32 công việc; ghi trước logout và phiên mới không nhận sự kiện cũ |
| groups_integration | 7 tình huống: offline/restart/lịch sử; quyền thành viên và chủ lời mời/từ chối; rời/chuyển chủ/hủy lời mời/xóa nhóm; phân trang UTF-8 và cursor không giảm/thứ tự chung với tin riêng; xác thực/giới hạn; rollback khi lỗi ghi và không giả sender; các lệnh CLI nhóm thật |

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

## 4. Chạy thử bạn bè và tin offline

1. Alice /find @bob, /add @bob khi Bob offline.
2. Bob login, /requests, /accept <id>; quan hệ được lưu ở server.
3. Alice /msg @bob Chào Bob; Bob trả lời bằng /msg @alice Chào Alice.
4. Bob logout; Alice vẫn gửi được tin. Bob login, /friends lấy user_id Alice,
   /history <alice_id> để đọc tin lúc offline. GUI tự tải khi chọn Alice.
5. Alice kết bạn Charlie rồi gửi cho cả Bob và Charlie; mỗi người chỉ nhận tin
   của mình. Đổi người không kết thúc hoặc hủy cuộc trò chuyện còn lại.
6. Restart server, đăng nhập bằng trình duyệt khác: bạn bè, pending và tin đã lưu còn nguyên.
7. Thử từ chối, yêu cầu trùng, tự kết bạn, tìm sai username và gửi khi chưa là bạn.

## 5. Chưa nghiệm thu

- Mất mạng im lặng: cần heartbeat ở M4. M1 xử lý FIN, reset và các lỗi socket đã phát hiện.
- Hai máy khác nhau trong LAN, firewall và chế độ mạng WSL2.
- Hiệu năng, độ trễ và tải của tính năng chat thực tế.

Mốc kế tiếp là M4: heartbeat, demo LAN, kiểm thử tải và báo cáo.
Các luồng nhóm đã kiểm tra được mô tả ở [GROUPS.md](GROUPS.md).

## 6. Kiểm thử GUI bổ sung

6 Node test cho bridge/framing và 17 browser test dùng C++/SQLite thật. Sáu bài
giữ các luồng login, online, ghi chú, mật khẩu, phiên trùng, mobile, disconnect,
byte UTF-8/XSS và độ tương phản. Năm bài mới kiểm tra tìm @username offline,
yêu cầu nhận/đã gửi qua reload, chấp nhận/từ chối, bạn bè nhắn offline hai chiều,
trình duyệt mới, nhiều người/không lộ tin, bản nháp riêng, Tất cả/Online,
mobile và 22 tin/phân trang. Hướng dẫn ở [UI.md](UI.md).
Một bài kiểm tra thứ tự cuộc trò chuyện khi gửi/nhận và gửi offline, giữ chọn/draft,
không đổi thứ tự chỉ vì mở chat/online, làm mới và đăng nhập trên trình duyệt mới.
Hai bài preview kiểm tra chấm xanh/xám và không còn chữ trạng thái trong dòng
preview, chưa có tin thì không có dòng, tiền tố Bạn:, chữ đậm chưa đọc qua reload,
đọc khi đang xem và không tự đọc khi app ở nền hoặc danh sách mobile đang mở.
Ba bài nhóm kiểm tra nhóm ba người, mời online/offline, lịch sử trước khi tham gia
và sau đăng nhập lại, tên người gửi, tin offline/chưa đọc, thứ tự chung với chat riêng,
chuyển trưởng nhóm/xóa khi người cuối rời, cùng tạo nhóm và bản nháp trên mobile.
