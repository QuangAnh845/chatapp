# Giao diện Chatapp

## 1. Phạm vi

Giao diện React mở trong trình duyệt, tham khảo cách bố trí sidebar, danh sách
người dùng và khung nội dung của Messenger/Zalo. Tông sáng, xanh dương; nút và
thanh chọn và nút biểu tượng dùng Liquid Glass UI. Bố cục tự đổi sang danh sách/khung nội dung
riêng trên màn hình nhỏ.

Chức năng hiện hoạt động:

- Đăng nhập bằng tài khoản SQLite của server C++, hiện/ẩn mật khẩu, lỗi đăng nhập.
- Danh sách online ban đầu và cập nhật USER_ONLINE/USER_OFFLINE theo thời gian thực.
- Lọc online, tìm username, làm mới danh sách và xem trạng thái từng người.
- Ghi chú cá nhân: gửi ECHO tới server, hiển thị kết quả, trạng thái đang gửi/lỗi,
  tìm nội dung, emoji, Enter gửi và Shift+Enter xuống dòng.
- Đăng xuất, xử lý mất kết nối và xoá ghi chú khỏi bộ nhớ khi phiên kết thúc.
- Mời chat riêng, chấp nhận/từ chối, hủy và nhận thông báo lời mời hết hạn sau 60 giây.
- Tin nhắn hai chiều, emoji, tìm tin, xuống dòng, kết thúc và chuyển sang người khác.
- Thông báo khi bên kia kết thúc, logout hoặc ngắt kết nối; bản nháp riêng từng người.
- Tab **Tất cả** giữ người đã chat khi họ offline, kể cả sau tải lại/đăng nhập lại.
  Tab **Online** chỉ hiện người đang kết nối. Người có tin nhắn đã lưu được tải
  từ server, kể cả trên trình duyệt khác. Chat chưa có tin nhắn vẫn nhớ ID/username
  trong localStorage theo tài khoản trên trình duyệt này.

Ghi chú là nội dung trong bộ nhớ của cửa sổ hiện tại, không phải lịch sử được
lưu trong SQLite. Reload, đóng trang, mất kết nối hoặc logout sẽ làm mất ghi chú.
Không có tài khoản đăng nhập hoặc dữ liệu tin nhắn giả trong giao diện.

Chat riêng được xử lý bởi server C++. Chọn user online rồi **Mời trò chuyện**;
người nhận bấm **Chấp nhận** để mở ô soạn tin. Một user chỉ có một chat hoặc
lời mời chờ. Chọn người khác rồi **Chuyển cuộc trò chuyện** sẽ kết thúc chat cũ
trước khi gửi lời mời mới. Nút dấu X trên header **Kết thúc trò chuyện** giữ tài khoản online.

Tin nhắn riêng được lưu trong SQLite ở server. Chọn người đã chat để xem lại,
kể cả khi họ offline hoặc bạn đã reload/logout. Mỗi trang tối đa 20 tin và được
giới hạn theo byte; bấm **Xem tin nhắn cũ hơn** để tải tiếp. Dấu tick xác nhận
đã lưu, không xác nhận đã đọc. Chỉ hai người tham gia đọc được lịch sử của họ.
Server tự thêm bảng lịch sử khi khởi động, giữ nguyên tài khoản hiện có.
Xem [HISTORY.md](HISTORY.md). Tin từ các phiên trước khi triển khai lưu trữ không
thể khôi phục; ghi chú cá nhân vẫn chỉ giữ trong phiên.
Chat nhóm chưa được triển khai.

## 2. Kiến trúc

```mermaid
flowchart LR
    UI[React trong trình duyệt] <-->|WebSocket JSON| Bridge[Node.js bridge cục bộ]
    Bridge <-->|TCP: header 4 byte + JSON| Server[C++ poll server]
    Server --- Worker[Worker xác thực]
    Worker --- DB[(SQLite)]
    Server --- History[Worker lịch sử]
    History --- DB
```

Trình duyệt không mở raw TCP socket như client C++. Mỗi kết nối WebSocket có
một TCP socket riêng ở bridge, do đó server vẫn quản lý một phiên/tài khoản và
các client GUI/terminal có thể dùng chung server.

Bridge chỉ chuyển đổi cách đóng khung. Xác thực, danh sách online, chat riêng và quyền phiên
được xử lý bởi server C++; frontend và bridge không truy cập trực tiếp SQLite.
Bridge giới hạn 64 kết nối, 64 KiB/message và 1 MiB dữ liệu chờ gửi mỗi chiều.
Đóng tab hoặc WebSocket sẽ đóng TCP socket tương ứng.

## 3. Chạy bản build

Thực hiện trong Ubuntu/WSL2, với Node.js >= 22.12 (Node 26 LTS đã được cài trên
máy phát triển). Trong terminal đang mở từ trước khi cài nvm, chạy `source ~/.bashrc`.

Terminal 1, từ thư mục gốc repo:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j 2
./build/seed_users
./build/chat_server 127.0.0.1 5555
```

Terminal 2:

```bash
cd ui
npm ci
npm run build
npm start
```

Mở **http://localhost:5173** trong trình duyệt Windows hoặc Linux. Đăng nhập
`alice`, mật khẩu demo `Chatapp123!`. Mở cửa sổ khác bằng `bob` để thấy cập nhật
online/offline và thử mời/nhắn tin hai chiều. Một tài khoản chỉ đăng nhập một nơi, kể cả khi dùng đồng thời GUI
và client terminal.

Mặc định bridge lắng nghe `127.0.0.1:5173`, kết nối server `127.0.0.1:5555`.
Chỉ nhận WebSocket từ origin localhost/127.0.0.1 đúng cổng giao diện.
Đây là giao diện chạy cục bộ; chưa cấu hình xuất bản ra Internet.

Đổi server đích hoặc cổng giao diện bằng biến môi trường ở tiến trình Node:

```bash
CHAT_HOST=127.0.0.1 CHAT_PORT=5556 UI_PORT=5174 npm start
```

Các giá trị được đặt bởi người chạy bridge, không được nhận tuỳ ý từ trang web.
Database khác vẫn cấu hình bằng tham số của `chat_server` như trong BUILD.md.

## 4. Phát triển giao diện

Giữ server C++ đang chạy, thay `npm start` bằng:

```bash
npm run dev
```

Lệnh này quản lý hai tiến trình: bridge trên 4781 và Vite trên 5173. Vite proxy
`/socket` tới bridge; thay đổi React/CSS được cập nhật tự động. Ctrl+C dừng cả hai.
Không chạy `npm start` và `npm run dev` cùng lúc vì cùng dùng cổng 5173.

## 5. Kiểm thử

```bash
cd ui
npm run build
npm test
npx playwright install chromium
npm run test:e2e
```

Trên Ubuntu thiếu thư viện chạy Chromium, cài một lần bằng
`npx playwright install-deps chromium` (cần quyền cài gói hệ thống).

- Node test: 6 tình huống framing và bridge, gồm UTF-8, dữ liệu chia nhỏ/gộp,
  socket riêng mỗi tab, đóng tab giải phóng TCP, từ chối origin khác và frame lỗi.
- Playwright: 11 tình huống GUI với server C++ và SQLite thật. Kiểm tra đăng nhập,
  hai user online/offline, ghi chú, tìm kiếm, logout, lỗi mật khẩu, phiên trùng,
  mobile, emoji, mất kết nối, giới hạn byte UTF-8 và HTML hiển thị như văn bản.
  Tab đang chọn được kiểm tra độ tương phản khi hệ điều hành dùng chế độ tối/sáng.
  Ba tình huống chat riêng kiểm tra ba browser, BUSY, không lộ tin cho người ngoài,
  chuyển chat, bản nháp riêng, đóng tab, từ chối/hủy/kết thúc và nhận lời mời trên mobile.
  Một tình huống kiểm tra người offline vẫn ở Tất cả sau làm mới/tải lại/đăng nhập,
  không ở Online, không lộ sang tài khoản khác và không bị trùng khi online lại.
  Một tình huống gửi 22 tin, reload/login, tải trang cũ, đăng nhập ở context mới
  không có localStorage, kiểm tra người gửi/người nhận và tách lịch sử giữa các tài khoản.
- Browser test tự seed database tạm, chọn cổng TCP khả dụng và khởi động UI trên
  5173. Nếu giao diện đang chạy trên 5173, có thể dùng cổng riêng cho kiểm thử:
  `UI_TEST_PORT=5174 npm run test:e2e`.
- Ảnh chụp desktop/mobile nằm trong `ui/artifacts/`, được Git bỏ qua.

Các bài CTest C++ vẫn chạy riêng theo BUILD.md, gồm nghiệp vụ và TCP/CLI chat riêng.
Kiểm thử này chưa nghiệm thu nhóm, heartbeat hoặc demo hai máy.

## 6. Thành phần

```text
ui/src/App.tsx                Màn hình đăng nhập và workspace
ui/src/components/glass-icon-button.tsx Nút biểu tượng dùng chung: kính, hover/nhấn, active/disabled
ui/src/index.css              Bố cục và phong cách giao diện
ui/src/hooks/use-chat.ts      Trạng thái user, online, ghi chú, lời mời và chat riêng
ui/src/lib/connection.ts      WebSocket, request_id và timeout
ui/src/lib/conversation-contacts.ts Danh sách người đã chat trong localStorage theo tài khoản
ui/src/components/liquid-glass/ Thành phần gốc được cài từ Liquid Glass UI
ui/bridge/                    HTTP static server, WebSocket–TCP, framing
ui/scripts/                   Chạy dev và server kiểm thử
ui/e2e/                       Kiểm thử trình duyệt
```

Liquid Glass được cài bằng shadcn 4.24.1; các file gốc giữ nguyên. UI SDK được
pin đúng phiên bản `0.1.0-beta.13`, các dependency khác được cố định trong
`package.json` và `package-lock.json`. Nguồn và bản quyền ở
[third-party/README.md](../ui/third-party/README.md).
