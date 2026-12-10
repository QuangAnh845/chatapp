# Build, chạy và kiểm thử bộ khung TCP

## 1. Mốc hiện tại

M0 có server TCP phục vụ nhiều kết nối bằng `poll()`/nonblocking I/O và client
terminal có thread nhận độc lập. Hai thao tác chạy được là PING và ECHO.
ECHO trả dữ liệu về chính người gửi để kiểm tra đường truyền, chưa chuyển tới user khác.

Đã bổ sung phần lưu trữ tài khoản của M1: SQLite, hash/xác minh mật khẩu bằng
libsodium và công cụ `seed_users`. Server chưa xử lý đăng nhập qua mạng.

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

- `framing`: byte order, mọi điểm tách header/body, gộp frame, Unicode,
  frame tối đa, độ dài lỗi, request envelope.
- `tcp_integration`: server thật trên cổng tự cấp, frame tách/gộp, lỗi JSON/UTF-8,
  frame quá lớn, ngắt giữa frame, TCP half-close, Unicode lớn, giới hạn phản hồi,
  20 client đồng thời, client đọc chậm và client CLI thật.
- `accounts`: hash Argon2id, kiểm tra mật khẩu đúng/sai, salt riêng, giới hạn đầu
  vào và bảo toàn tài khoản hiện có.
- `seed_users_integration`: SQLite trên file thật; seed lặp, thêm tài khoản thiếu,
  rollback khi lỗi giữa chừng, unique username, đường dẫn mặc định và đầu vào lỗi.

Script test tự khởi động và dọn server/client, không dùng cổng cố định hay thư viện pip.

Chạy riêng integration để xem từng tình huống:

```bash
python3 tests/integration.py --server build/chat_server --client build/chat_client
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
/ping
/echo Xin chào 👋
/raw {"version":1,"type":"LOGIN","request_id":"manual-1","payload":{"username":"alice","password":"example-only"}}
/quit
```

`/ping` nhận RESPONSE có `pong: true`; `/echo` nhận lại nội dung.
LOGIN hiện nhận `NOT_IMPLEMENTED`; công cụ seed chưa được nối vào luồng xác thực mạng.
Server gửi HELLO ngay khi kết nối, trong đó có danh sách thao tác đã triển khai.
Không nhập mật khẩu thật vào `/raw`; lệnh này chỉ dùng debug giao thức.

Tắt server bằng Ctrl+C; các client đang kết nối hiển thị mất kết nối và tự thoát.
Client trả exit code 0 khi `/quit`/EOF bình thường, 1 khi kết nối hoặc I/O thất bại.
EOF đóng kết nối ngay, không đợi các request còn chờ; kiểm tra tương tác nên đợi
phản hồi trước khi `/quit` hoặc đóng stdin.

## 6. Tham số và giới hạn hiện tại

```text
chat_server [IPv4 bind address] [port]
chat_client [server host] [port]
```

Mặc định: `127.0.0.1:5555`. Server cho phép port `0` để hệ điều hành tự chọn
và in `LISTENING <host> <port>`. Client chấp nhận IPv4 hoặc hostname.

Server hiện giới hạn 64 kết nối, 64 KiB/frame, 1 MiB hàng đợi gửi/kết nối;
đóng kết nối có frame dở quá 15 giây hoặc hàng đợi không gửi tiến triển quá 30 giây.
Mỗi vòng xử lý tối đa 64 KiB đọc và 64 KiB ghi cho một client để chia lượt phục vụ.
Lỗi dữ liệu không được dùng làm log nội dung thô, tránh in dữ liệu LOGIN tương lai.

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
server/main.cpp     poll, nonblocking, bộ đệm/timeout từng kết nối, PING/ECHO
server/auth/        Khởi tạo libsodium, hash/xác minh mật khẩu
server/storage/     Bảng users và truy vấn SQLite
client/main.cpp     Đọc lệnh, luồng nhận, hiển thị thông điệp
tools/seed_users.cpp Công cụ thêm tài khoản demo
tests/              Unit test C++ và integration test Python
docs/               Yêu cầu, giao thức, hướng dẫn này
```

Đã có công cụ tạo tài khoản mẫu; client/server vẫn chưa hỗ trợ LOGIN.
Không xem PING/ECHO là bài chat hoàn chỉnh.
