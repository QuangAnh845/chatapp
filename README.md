# chatapp

Ứng dụng chat client–server bằng C++17, phục vụ bài tập lớn môn Lập trình mạng.
Project sử dụng TCP socket POSIX trên Linux/Ubuntu WSL2, với giao diện terminal.

## Trạng thái hiện tại

Project đang ở mốc **M0: bộ khung truyền dữ liệu TCP**. Server phục vụ nhiều
client; mỗi client có thể kiểm tra kết nối và gửi dữ liệu để server trả lại.

Đã triển khai:

- Server sử dụng `poll()` và socket nonblocking để xử lý nhiều kết nối.
- Client có thread nhận dữ liệu độc lập với phần nhập lệnh.
- Đóng khung thông điệp bằng header độ dài 4 byte và JSON UTF-8.
- Xử lý frame bị chia nhỏ, nhiều frame gộp chung và gửi chưa hết dữ liệu.
- Thông điệp `HELLO`, thao tác `PING`/`ECHO` và phản hồi lỗi.
- Giới hạn bộ đệm, timeout I/O và xử lý ngắt kết nối.
- Kiểm thử framing và tích hợp TCP, gồm 20 client đồng thời.

Chức năng sẽ triển khai tiếp:

- Đăng nhập, tài khoản mẫu và danh sách user online.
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
| Build và kiểm thử | CMake, CTest, Python standard library |

SQLite và libsodium sẽ được bổ sung ở mốc đăng nhập; chưa cần cài ở M0.

## Cài đặt và build

Chạy các lệnh sau trong terminal Ubuntu/Linux. Trên Windows, sử dụng Ubuntu
WSL2; project hiện không build trực tiếp bằng MinGW/MSVC.

```bash
sudo apt-get update
sudo apt-get install -y g++ cmake make nlohmann-json3-dev python3
```

Từ thư mục gốc của project:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j 2
```

Nếu repo nằm tại `F:\Code\chatapp` trên Windows, vào thư mục đó từ WSL bằng
`cd /mnt/f/Code/chatapp` trước khi build.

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

Hai bộ kiểm thử gồm:

- `framing`: byte order, tách/gộp frame, Unicode, giới hạn độ dài và envelope JSON.
- `tcp_integration`: 12 tình huống trên server/client thật, gồm dữ liệu lỗi,
  ngắt kết nối, TCP half-close, client đọc chậm và 20 client đồng thời.

Script tích hợp tự khởi động server trên cổng khả dụng và dọn tiến trình sau khi
chạy; không cần mở server thủ công hoặc cài gói Python bên ngoài.

## Cấu trúc thư mục

```text
chatapp/
├── CMakeLists.txt
├── common/          # Framing, giao thức JSON và tiện ích socket
├── server/          # Server poll/nonblocking
├── client/          # Client terminal và thread nhận dữ liệu
├── tests/           # Kiểm thử C++ và Python
└── docs/            # Yêu cầu, đặc tả và hướng dẫn chi tiết
```

## Tài liệu

- [Yêu cầu và phạm vi](docs/REQUIREMENTS.md): nghiệp vụ, tiêu chí nghiệm thu và lộ trình.
- [Đặc tả giao thức](docs/PROTOCOL.md): framing, request, response, event và mã lỗi.
- [Hướng dẫn build và chạy](docs/BUILD.md): tham số, giới hạn I/O và cách kiểm thử.
