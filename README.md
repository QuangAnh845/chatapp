# chatapp

Ứng dụng chat client–server bằng C++17, phục vụ bài tập lớn môn Lập trình mạng.
Project sử dụng TCP socket POSIX trên Linux/Ubuntu WSL2, với giao diện terminal.

## Trạng thái hiện tại

Project đã hoàn thành **M0: bộ khung truyền dữ liệu TCP** và phần lưu trữ tài khoản
của M1. Server phục vụ nhiều client; mỗi client có thể kiểm tra kết nối và gửi dữ
liệu để server trả lại. Công cụ riêng dùng để tạo cơ sở dữ liệu và tài khoản mẫu.

Đã triển khai:

- Server sử dụng `poll()` và socket nonblocking để xử lý nhiều kết nối.
- Client có thread nhận dữ liệu độc lập với phần nhập lệnh.
- Đóng khung thông điệp bằng header độ dài 4 byte và JSON UTF-8.
- Xử lý frame bị chia nhỏ, nhiều frame gộp chung và gửi chưa hết dữ liệu.
- Thông điệp `HELLO`, thao tác `PING`/`ECHO` và phản hồi lỗi.
- Giới hạn bộ đệm, timeout I/O và xử lý ngắt kết nối.
- Kiểm thử framing và tích hợp TCP, gồm 20 client đồng thời.
- Bảng tài khoản SQLite, hash mật khẩu Argon2id bằng libsodium.
- Công cụ `seed_users` tạo 10 tài khoản mẫu và giữ nguyên tài khoản đã tồn tại.

Chức năng sẽ triển khai tiếp:

- Đăng nhập, quản lý phiên và danh sách user online.
- Chat riêng, kết thúc cuộc trò chuyện và chuyển người chat.
- Tạo nhóm, mời, tham gia, rời nhóm và gửi tin nhóm.
- Heartbeat để phát hiện mất mạng, demo LAN và kiểm thử tải đầy đủ.

**ECHO hiện chỉ trả dữ liệu về chính client gửi. Đăng nhập và chuyển tin giữa
các user chưa được triển khai.**

## Công nghệ

| Thành phần | Công nghệ |
|---|---|
| Ngôn ngữ | C++17 |
| Môi trường | Linux hoặc Ubuntu trên WSL2 |
| Mạng | TCP/IPv4, POSIX socket |
| Xử lý kết nối | `poll()`, nonblocking I/O |
| Đa luồng | `std::thread` ở client |
| Dữ liệu truyền | JSON UTF-8, nlohmann/json |
| Tài khoản | SQLite, libsodium/Argon2id |
| Build và kiểm thử | CMake, CTest, Python standard library |

## Cài đặt và build

Chạy các lệnh sau trong terminal Ubuntu/Linux. Trên Windows, sử dụng Ubuntu
WSL2; project hiện không build trực tiếp bằng MinGW/MSVC.

```bash
sudo apt-get update
sudo apt-get install -y g++ cmake make nlohmann-json3-dev python3 libsqlite3-dev libsodium-dev pkg-config
```

Từ thư mục gốc của project:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j 2
```

Nếu repo nằm tại `F:\Code\chatapp` trên Windows, vào thư mục đó từ WSL bằng
`cd /mnt/f/Code/chatapp` trước khi build.

## Tạo tài khoản mẫu

Từ thư mục gốc của project, sau khi build:

```bash
./build/seed_users
```

Công cụ tạo `data/chatapp.sqlite3` và thêm 10 tài khoản mẫu. Chạy lại chỉ thêm
tài khoản còn thiếu, không thay đổi ID hoặc mật khẩu của tài khoản đã có.
Xem danh sách tài khoản và mật khẩu demo tại [ACCOUNTS.md](docs/ACCOUNTS.md).
File cơ sở dữ liệu được bỏ qua bởi Git. Server hiện chưa đọc tài khoản để xử lý LOGIN.

## Chạy thử

Terminal thứ nhất, khởi động server:

```bash
./build/chat_server 127.0.0.1 5555
```

Terminal thứ hai, khởi động client:

```bash
./build/chat_client 127.0.0.1 5555
```

Có thể mở thêm client bằng các terminal khác. Nhập từng lệnh và đợi phản hồi:

```text
/ping
/echo Xin chào!
/help
/quit
```

- `/ping`: server phản hồi `pong: true`.
- `/echo <text>`: server trả lại nội dung đã gửi.
- `/help`: hiển thị các lệnh hiện có.
- `/quit`: đóng client.

Client còn có `/raw <JSON request>` để kiểm tra giao thức. Các thao tác đã đặc tả
nhưng chưa triển khai, chẳng hạn `LOGIN`, hiện trả lỗi `NOT_IMPLEMENTED`.

Địa chỉ và cổng mặc định là `127.0.0.1:5555`. Dùng Ctrl+C để dừng server;
client đang kết nối sẽ thông báo mất kết nối và tự thoát.

## Kiểm thử

Sau khi build:

```bash
ctest --test-dir build --output-on-failure
```

Bốn bộ kiểm thử gồm:

- `framing`: byte order, tách/gộp frame, Unicode, giới hạn độ dài và envelope JSON.
- `tcp_integration`: 12 tình huống trên server/client thật, gồm dữ liệu lỗi,
  ngắt kết nối, TCP half-close, client đọc chậm và 20 client đồng thời.
- `accounts`: hash/xác minh mật khẩu, salt riêng, giới hạn đầu vào và lưu trữ tài khoản.
- `seed_users_integration`: 6 tình huống trên SQLite thật, gồm chạy lại, bổ sung tài
  khoản thiếu, rollback khi lỗi và kiểm tra tính toàn vẹn dữ liệu.

Script tích hợp tự khởi động server trên cổng khả dụng và dọn tiến trình sau khi
chạy; không cần mở server thủ công hoặc cài gói Python bên ngoài.

## Cấu trúc thư mục

```text
chatapp/
├── CMakeLists.txt
├── common/          # Framing, giao thức JSON và tiện ích socket
├── server/          # Server poll/nonblocking
├── client/          # Client terminal và thread nhận dữ liệu
├── tools/           # Công cụ tạo tài khoản mẫu
├── tests/           # Kiểm thử C++ và Python
└── docs/            # Yêu cầu, đặc tả và hướng dẫn chi tiết
```

## Tài liệu

- [Yêu cầu và phạm vi](docs/REQUIREMENTS.md): nghiệp vụ, tiêu chí nghiệm thu và lộ trình.
- [Đặc tả giao thức](docs/PROTOCOL.md): framing, request, response, event và mã lỗi.
- [Hướng dẫn build và chạy](docs/BUILD.md): tham số, giới hạn I/O và cách kiểm thử.
- [Tài khoản mẫu](docs/ACCOUNTS.md): công cụ seed, dữ liệu SQLite và password hash.
