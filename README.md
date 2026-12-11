# chatapp

Ứng dụng chat client–server bằng C++17, phục vụ bài tập lớn môn Lập trình mạng.
Project sử dụng TCP socket POSIX trên Linux/Ubuntu WSL2, có client terminal
và giao diện React mở trong trình duyệt.

## Trạng thái hiện tại

Project đã hoàn thành **M0: bộ khung TCP**, **M1: đăng nhập, quản lý phiên,
danh sách online**, **M2: chat riêng** và **M3: chat nhóm**. Client terminal và GUI dùng chung
server C++, tài khoản SQLite và giao thức chat.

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
- Xác thực qua worker riêng, hàng đợi giới hạn và pipe đánh thức vòng lặp mạng.
- `/login` với mật khẩu nhập ẩn, `/logout`, một phiên cho mỗi tài khoản.
- `/online`, snapshot sau login và sự kiện `USER_ONLINE`/`USER_OFFLINE`.
- Giao diện sáng tham khảo Messenger/Zalo, nút Liquid Glass, hỗ trợ màn hình nhỏ.
- GUI đăng nhập/online/logout qua server C++ thật; ghi chú cá nhân trong phiên.
- Tìm @username, gửi/chấp nhận/từ chối kết bạn, giữ quan hệ qua logout/restart.
- Bạn bè gửi/nhận tin UTF-8, kể cả khi người nhận offline; đổi người chat trực tiếp.
- Tab Tất cả giữ bạn bè online/offline, kể cả trên trình duyệt khác.
- Cuộc trò chuyện có tin gửi/nhận mới nhất lên đầu, giữ thứ tự sau đăng nhập lại.
- Chấm xanh/xám báo bạn bè online/offline; dòng xem trước hiện tin gần nhất,
  thêm “Bạn: ” cho tin mình gửi và in đậm tin nhận chưa đọc. Trạng thái đọc lưu SQLite.
- Tin nhắn riêng lưu SQLite ở server; xem lại sau reload, logout, restart server
  hoặc trên trình duyệt khác. Có nút tải thêm tin cũ và kiểm tra quyền từng tài khoản.

- Tạo nhóm, mời bạn bè online/offline, chấp nhận/từ chối, xem thành viên và rời nhóm.
- Tin nhóm và lịch sử lưu SQLite; preview/chưa đọc và thứ tự chung với tin riêng.
- Chủ nhóm rời tự chuyển quyền cho thành viên tham gia sớm nhất còn lại.

Chức năng sẽ triển khai tiếp:

- Heartbeat để phát hiện mất mạng, demo LAN và kiểm thử tải đầy đủ.

**Tin nhắn riêng và nhóm được xác nhận sau khi lưu SQLite thành công.**
Heartbeat chưa triển khai. Ghi chú ECHO vẫn chỉ giữ trong phiên hiện tại.

## Công nghệ

| Thành phần | Công nghệ |
|---|---|
| Ngôn ngữ | C++17 |
| Môi trường | Linux hoặc Ubuntu trên WSL2 |
| Mạng | TCP/IPv4, POSIX socket |
| Xử lý kết nối | `poll()`, nonblocking I/O |
| Đa luồng | Thread nhận ở client, worker xác thực ở server |
| Dữ liệu truyền | JSON UTF-8, nlohmann/json |
| Tài khoản | SQLite, libsodium/Argon2id |
| Giao diện | React 19, TypeScript, Tailwind CSS 4, Liquid Glass UI |
| Kết nối GUI | Node.js WebSocket–TCP bridge, Vite |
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
File cơ sở dữ liệu được bỏ qua bởi Git. Chạy seed trước khi mở server lần đầu.

## Chạy giao diện

Khởi động server C++ từ thư mục gốc, sau khi build và seed như trên:

```bash
./build/chat_server 127.0.0.1 5555
```

Ở terminal Ubuntu khác, từ thư mục gốc repo:

```bash
cd ui
npm ci
npm run build
npm start
```

Yêu cầu Node.js >= 22.12. Mở **http://localhost:5173**, đăng nhập `alice` với
mật khẩu demo `Chatapp123!`. Bấm **Tìm bạn mới**, tìm `@bob`, bấm **Kết bạn**.
Bob đăng nhập và **Chấp nhận kết bạn**. Hai người có thể nhắn trực tiếp, kể cả khi
người kia offline. Chọn bạn khác để đổi cuộc trò chuyện, không cần mời/kết thúc chat.
Để chat nhóm, chọn **Nhóm chat → Tạo nhóm mới**, đặt tên, rồi mở **Thông tin nhóm**
để mời bạn bè. Người nhận bấm **Tham gia nhóm** trên banner. Có thể gửi tin khi
thành viên khác offline; họ đọc lại khi đăng nhập. Rời nhóm trong **Thông tin nhóm**;
người cuối cùng rời sẽ xóa nhóm và lịch sử của nhóm.
Xem [hướng dẫn giao diện](docs/UI.md) để chạy dev, đổi cổng và kiểm thử trình duyệt.

## Chạy client terminal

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
/login alice
```

Khi hiện `Password (input hidden):`, nhập mật khẩu demo `Chatapp123!`, rồi đợi
RESPONSE của LOGIN. Mật khẩu không hiển thị khi gõ. Sau đó dùng:

```text
/online
/ping
/echo Xin chào!
/logout
```

- `/login <username>`: nhập mật khẩu riêng và đăng nhập.
- `/online`: xem các user khác đang online, sắp theo username.
- `/find <@username>`: tìm chính xác username, kể cả người offline.
- `/add <@username hoặc user_id>`: gửi yêu cầu kết bạn, sau khi /find để lấy ID.
- `/requests`: xem yêu cầu kết bạn đến và đã gửi.
- `/accept <id>`, `/reject <id>`: chấp nhận/từ chối yêu cầu nhận được.
- `/friends`: tải danh sách bạn bè; /msg có thể dùng username sau lệnh này.
- `/msg <@username hoặc user_id> <text>`: gửi trực tiếp cho bạn bè online/offline.
- `/chats [after_user_id]`: alias danh sách bạn bè, có phân trang.
- `/history <user_id> [before]`: lịch sử; dùng next_before để xem tin cũ hơn.
- `/gcreate <name>`, `/groups`: tạo và xem nhóm đang tham gia.
- `/gmembers <group_id>`, `/ginvite <group_id> <@username hoặc user_id>`: thành viên và mời bạn.
- `/ginvites`, `/gaccept <invite_id>`, `/greject <invite_id>`: xem và trả lời lời mời nhóm.
- `/gmsg <group_id> <text>`, `/ghistory <group_id> [before]`: gửi và xem lịch sử nhóm.
- `/gleave <group_id>`: rời nhóm; người cuối cùng rời sẽ xóa nhóm.
- `/logout`: đăng xuất và đóng client sau khi nhận phản hồi.
- `/ping`: server phản hồi `pong: true`.
- `/echo <text>`: server trả lại nội dung đã gửi.
- `/help`: hiển thị các lệnh hiện có.
- `/quit`: đóng client.

Mở thêm client và đăng nhập bằng `bob` để thấy cập nhật online/offline. Tài khoản
đăng nhập ở nơi khác bị từ chối với `ALREADY_ONLINE`. Client hiện in JSON để dễ
quan sát giao thức; các sự kiện online/offline tự xuất hiện khi có thay đổi.

Client còn có `/raw <JSON request>` để kiểm tra giao thức. PONG cho heartbeat
vẫn trả `NOT_IMPLEMENTED`. Khi đang chờ nhập mật khẩu, mọi dòng nhập
được coi là mật khẩu; dùng Ctrl+C để hủy và thoát, terminal sẽ khôi phục echo.

Địa chỉ và cổng mặc định là `127.0.0.1:5555`. Dùng Ctrl+C để dừng server;
client đang kết nối sẽ thông báo mất kết nối và tự thoát.

## Kiểm thử

Sau khi build:

```bash
ctest --test-dir build --output-on-failure
```

Chín bộ kiểm thử gồm:

- `sessions`: vòng đời phiên, từ chối trùng tài khoản, bỏ qua kết quả của phiên cũ.
- `auth_worker`: giới hạn 32 công việc, pipe thông báo và lỗi khởi động database.
- `framing`: byte order, tách/gộp frame, Unicode, giới hạn độ dài và envelope JSON.
- `tcp_integration`: 12 tình huống trên server/client thật, gồm dữ liệu lỗi,
  ngắt kết nối, TCP half-close, client đọc chậm và 20 client đồng thời.
- `accounts`: hash/xác minh mật khẩu, salt riêng, giới hạn đầu vào và lưu trữ tài khoản.
- `seed_users_integration`: 6 tình huống trên SQLite thật, gồm chạy lại, bổ sung tài
  khoản thiếu, rollback khi lỗi và kiểm tra tính toàn vẹn dữ liệu.
- `authentication`: 11 tình huống đăng nhập/online/logout thực tế và kiểm tra nhập
  ẩn mật khẩu bằng pseudo-terminal, kể cả khi Ctrl+C hoặc server ngắt.
- `friends_integration`: 10 tình huống TCP/CLI cho tìm offline, kết bạn qua restart,
  quyền, yêu cầu giao nhau, nhiều bạn, chuyển dữ liệu cũ, gửi offline từ terminal
  và metadata thứ tự tin gần nhất qua restart, gồm ID int64 lớn và kiểm tra quyền;
  preview/cursor đọc riêng từng người, đọc lặp/đọc cũ và giới hạn frame khi có 50 preview.
- `history_integration`: lưu qua restart, phân quyền, phân trang theo byte,
  lỗi ghi, PING khi database bận, giới hạn hàng đợi và logout khi đang ghi.
- `groups_integration`: 7 tình huống TCP/CLI cho nhóm, mời offline, lưu qua restart,
  quyền, chuyển chủ/rời/xóa nhóm, cursor đọc, thứ tự chung và rollback khi ghi lỗi.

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
├── ui/              # React UI, WebSocket–TCP bridge và browser tests
├── tests/           # Kiểm thử C++ và Python
└── docs/            # Yêu cầu, đặc tả và hướng dẫn chi tiết
```

## Tài liệu

- [Yêu cầu và phạm vi](docs/REQUIREMENTS.md): nghiệp vụ, tiêu chí nghiệm thu và lộ trình.
- [Đặc tả giao thức](docs/PROTOCOL.md): framing, request, response, event và mã lỗi.
- [Hướng dẫn build và chạy](docs/BUILD.md): tham số, giới hạn I/O và cách kiểm thử.
- [Tài khoản mẫu](docs/ACCOUNTS.md): công cụ seed, dữ liệu SQLite và password hash.
- [Kế hoạch kiểm thử](docs/TEST_PLAN.md): bằng chứng nghiệm thu M1/M2/M3 và phần chưa thực hiện.
- [Giao diện](docs/UI.md): cách chạy, tính năng hiện có và kiểm thử GUI.
- [Lưu lịch sử](docs/HISTORY.md): schema, API, bảo đảm ghi và cách xem lại tin nhắn.
- [Chat nhóm](docs/GROUPS.md): tạo/mời/tham gia/rời, lịch sử và quyền thành viên.
