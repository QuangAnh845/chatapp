# Build, chạy và kiểm thử M1/M2/M3

## 1. Mốc hiện tại

M0 và M1 đã có server `poll()`/nonblocking, client nhận trên thread riêng,
SQLite/libsodium, xác thực qua worker, quản lý phiên và danh sách online.
Các thao tác chạy được: PING, ECHO, LOGIN, LOGOUT, ONLINE_LIST,
USER_SEARCH, FRIEND_REQUEST, FRIEND_RESPOND, FRIEND_REQUESTS, FRIEND_LIST, PRIVATE_MESSAGE,
CHAT_LIST, CHAT_HISTORY và CHAT_MARK_READ.
M3 có GROUP_CREATE/LIST/MEMBERS/INVITE/INVITES/INVITE_ACCEPT/INVITE_REJECT/LEAVE/MESSAGE/HISTORY/MARK_READ.
Nhóm, lời mời, lịch sử và trạng thái đọc lưu SQLite. Heartbeat chưa triển khai.
ECHO chỉ trả về chính người gửi. Hướng dẫn nhóm ở [GROUPS.md](GROUPS.md).
Ngoài client terminal, có giao diện React dùng chung server C++; xem [UI.md](UI.md).

Yêu cầu sản phẩm: [REQUIREMENTS.md](REQUIREMENTS.md).
Giao thức đầy đủ và trạng thái triển khai: [PROTOCOL.md](PROTOCOL.md).

## 2. Cài phụ thuộc

Chạy trong Ubuntu/WSL2, không chạy CMake bằng compiler MinGW trên Windows:

```bash
sudo apt-get update
sudo apt-get install -y g++ cmake make nlohmann-json3-dev python3 libsqlite3-dev libsodium-dev pkg-config
```

CMake yêu cầu SQLite >= 3.24 và libsodium >= 1.0.15, tìm libsodium qua pkg-config.

## 3. Build và kiểm thử

Nếu repo ở `F:\Code\chatapp`, đường dẫn tương ứng trong WSL là:

```bash
cd /mnt/f/Code/chatapp
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j 2
ctest --test-dir build --output-on-failure
```

CTest chạy:

- `sessions`: trạng thái phiên, một phiên/tài khoản và loại kết quả connection_id cũ.
- `auth_worker`: 32 công việc tối đa, lấy kết quả qua pipe và lỗi mở database.
- `framing`: byte order, mọi điểm tách header/body, gộp frame, Unicode,
  frame tối đa, độ dài lỗi, request envelope.
- `tcp_integration`: server thật trên cổng tự cấp, frame tách/gộp, lỗi JSON/UTF-8,
  frame quá lớn, ngắt giữa frame, TCP half-close, Unicode lớn, giới hạn phản hồi,
  20 client đồng thời, client đọc chậm và client CLI thật.
- `accounts`: hash Argon2id, kiểm tra mật khẩu đúng/sai, salt riêng, giới hạn đầu
  vào và bảo toàn tài khoản hiện có.
- `seed_users_integration`: SQLite trên file thật; seed lặp, thêm tài khoản thiếu,
  rollback khi lỗi giữa chừng, unique username, đường dẫn mặc định và đầu vào lỗi.
- `authentication`: 11 tình huống đăng nhập và presence; kiểm tra client bằng
  pseudo-terminal để xác nhận ẩn mật khẩu và khôi phục echo khi thoát/ngắt.
- `friends_integration`: 10 tình huống tìm username offline, kết bạn/lưu qua restart,
  quyền, yêu cầu giao nhau, nhiều bạn, chuyển lịch sử cũ, CLI gửi offline và metadata
  tin gần nhất gồm int64 lớn, timestamp trùng, scope đúng từng cặp và qua restart;
  preview/cursor đọc riêng từng user, cursor chỉ tăng, và 50 preview vẫn dưới 64 KiB.
- `history_integration`: 7 tình huống lưu tin qua restart, phân quyền/phân trang,
  database bị khóa, lỗi commit, giới hạn 32 công việc và logout khi đang ghi.

Script test tự khởi động và dọn server/client, không dùng cổng cố định hay thư viện pip.

Chạy riêng integration để xem từng tình huống:

```bash
python3 tests/integration.py --server build/chat_server --client build/chat_client
python3 tests/auth_integration.py --server build/chat_server --client build/chat_client --seed build/seed_users
```

## 4. Tạo dữ liệu tài khoản

Chạy từ thư mục gốc của repo sau khi build:

```bash
./build/seed_users
```

Mặc định tạo thư mục `data/` và database `data/chatapp.sqlite3`. Có thể chỉ định file khác:

```bash
./build/seed_users data/demo.sqlite3
```

Chạy lần đầu trên database mới in `Added 10`; chạy lại in `Added 0` và giữ nguyên
tài khoản cũ. Công cụ không in mật khẩu hoặc hash. Danh sách tài khoản, mật khẩu
demo và thiết kế bảng được mô tả tại [ACCOUNTS.md](ACCOUNTS.md).

## 5. Chạy thủ công

Terminal Ubuntu thứ nhất:

```bash
cd /mnt/f/Code/chatapp
./build/chat_server 127.0.0.1 5555
```

Terminal Ubuntu thứ hai, và có thể mở thêm terminal thứ ba:

```bash
cd /mnt/f/Code/chatapp
./build/chat_client 127.0.0.1 5555
```

Nhập từng lệnh rồi đợi phản hồi:

```text
/login alice
```

Ở dòng nhập mật khẩu, gõ `Chatapp123!` (không hiện khi gõ). Đợi RESPONSE của LOGIN,
rồi dùng:

```text
/online
/ping
/echo Xin chào 👋
/logout
```

`/ping` nhận RESPONSE có `pong: true`; `/echo` nhận lại nội dung.
LOGIN nhận user, online_users (loại chính mình) và groups `[]`; dùng `/groups` để tải nhóm. Mở client
khác, đăng nhập `bob` bằng cùng mật khẩu demo để thấy USER_ONLINE. Khi bob dùng
`/logout` hoặc `/quit`, alice nhận USER_OFFLINE. `/online` luôn trả snapshot mới.

`/logout` đợi phản hồi rồi thoát; `/quit` đóng ngay. Đăng nhập trùng tài khoản
nhận ALREADY_ONLINE. Khi chờ nhập mật khẩu, Ctrl+C hủy và thoát, khôi phục echo.
Server gửi HELLO ngay khi kết nối, trong đó có danh sách thao tác đã triển khai.
`/raw <JSON>` chỉ dùng debug giao thức; đăng nhập thông thường dùng `/login`.

Tắt server bằng Ctrl+C; các client đang kết nối hiển thị mất kết nối và tự thoát.
Client trả exit code 0 khi `/logout`, `/quit`, Ctrl+C hoặc EOF bình thường;
1 khi kết nối hoặc I/O thất bại.
EOF đóng kết nối ngay, không đợi các request còn chờ; kiểm tra tương tác nên đợi
phản hồi trước khi `/quit` hoặc đóng stdin.

## 6. Tham số và giới hạn hiện tại

```text
chat_server [IPv4 bind address] [port] [database path]
chat_client [server host] [port]
```

Mặc định: `127.0.0.1:5555`. Server cho phép port `0` để hệ điều hành tự chọn
và in `LISTENING <host> <port>`. Client chấp nhận IPv4 hoặc hostname.
Database mặc định `data/chatapp.sqlite3`, tính từ thư mục hiện tại. Chạy seed
trước lần đầu để tạo thư mục và tài khoản. Server chỉ tạo schema nếu chưa có,
không tự seed. Không mở được database thì server báo lỗi và thoát trước khi listen.

Dùng database khác phải truyền đúng file đã seed:

```bash
./build/seed_users data/demo.sqlite3
./build/chat_server 127.0.0.1 5555 data/demo.sqlite3
```

Server hiện giới hạn 64 kết nối, 64 KiB/frame, 1 MiB hàng đợi gửi/kết nối;
đóng kết nối có frame dở quá 15 giây hoặc hàng đợi không gửi tiến triển quá 30 giây.
Mỗi vòng xử lý tối đa 64 KiB đọc và 64 KiB ghi cho một client để chia lượt phục vụ.
Lỗi dữ liệu không được dùng làm log nội dung thô, tránh in dữ liệu LOGIN.
Một worker xử lý xác thực, tối đa 32 công việc gồm cả kết quả chưa được lấy;
quá tải trả LIMIT_EXCEEDED. Kết quả xác thực không chặn I/O của các kết nối khác.
Hiện chưa có heartbeat, nên sự cố mất mạng im lặng chưa có bảo đảm phát hiện trong 30 giây.

Muốn lắng nghe trên các interface IPv4:

```bash
./build/chat_server 0.0.0.0 5555
```

Demo hai máy còn cần cấu hình firewall và mạng WSL2 phù hợp. Loopback demo ở trên
không chứng minh đã chạy LAN; đó là bài nghiệm thu ở mốc sau.

## 7. Bố cục mã

```text
common/framing.*     Mã hóa và giải mã frame theo luồng byte
common/protocol.*    Envelope JSON, phản hồi/lỗi, danh sách thao tác dự kiến
common/socket.*      RAII file descriptor, listen/connect, gửi hết ở client
server/main.cpp     poll, I/O, dispatch request và phát sự kiện online/offline
server/auth/        Hash/xác minh mật khẩu, worker và pipe thông báo
server/sessions/    Trạng thái phiên, connection_id và danh sách online
server/storage/     Bảng users và truy vấn SQLite
client/main.cpp     Đọc lệnh, luồng nhận, hiển thị thông điệp
tools/seed_users.cpp Công cụ thêm tài khoản demo
tests/              Unit test C++ và integration test Python
docs/               Yêu cầu, giao thức, hướng dẫn này
```

Xem [TEST_PLAN.md](TEST_PLAN.md) để biết các tình huống đã kiểm tra ở M1/M2.
