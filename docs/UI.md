# Giao diện Chatapp

## 1. Phạm vi

Giao diện React mở trong trình duyệt, tham khảo cách bố trí sidebar, danh sách
người dùng và khung nội dung của Messenger/Zalo. Tông sáng, xanh dương; nút và
thanh chọn và nút biểu tượng dùng Liquid Glass UI. Bố cục tự đổi sang danh sách/khung nội dung
riêng trên màn hình nhỏ.

Chức năng hiện hoạt động:

- Đăng nhập bằng tài khoản SQLite của server C++, hiện/ẩn mật khẩu, lỗi đăng nhập.
- Danh sách online ban đầu và cập nhật USER_ONLINE/USER_OFFLINE theo thời gian thực.
- Lọc qua tab Online, tìm username và xem trạng thái từng người; online cập nhật tự động.
- Ghi chú cá nhân: gửi ECHO tới server, hiển thị kết quả, trạng thái đang gửi/lỗi,
  tìm nội dung, emoji, Enter gửi và Shift+Enter xuống dòng.
- Đăng xuất, xử lý mất kết nối và xoá ghi chú khỏi bộ nhớ khi phiên kết thúc.
- Tìm người mới bằng username như @bob, gửi/chấp nhận/từ chối kết bạn.
- Yêu cầu nhận được hiện trên banner và trong cửa sổ Tìm bạn mới, giữ khi offline.
- Thanh bên chỉ còn Tin nhắn, Nhóm chat và Tài khoản của tôi. Tìm/yêu cầu kết bạn
  cùng truy cập bằng Tìm bạn mới; đăng xuất trong Tài khoản của tôi. Bảng thông tin
  cuộc trò chuyện không có khung Đang đăng nhập hoặc nút đăng xuất lặp lại.
- Bạn bè gửi tin trực tiếp, kể cả khi người kia offline, không có lời mời mở chat.
- Chuyển nhiều người, bản nháp riêng, emoji, tìm lịch sử và tải thêm tin cũ.
- Cuộc trò chuyện với bạn bè được sắp theo tin gửi/nhận gần nhất, mới nhất ở đầu.
  Thứ tự giữ qua làm mới, reload và đăng nhập ở trình duyệt khác. Bạn chưa có tin
  nằm sau các cuộc trò chuyện đã có tin, sắp theo username khi cùng mức hoạt động.
- Trên avatar trong danh sách, chấm xanh là online, chấm xám là offline. Dòng dưới
  tên hiện tin mới nhất, có “Bạn: ” nếu mình gửi; chưa có tin thì không hiện dòng này.
  Tin nhận mới nhất chưa đọc dùng chữ đậm. Preview được giới hạn 120 ký tự để giữ
  khung mạng nhỏ; CSS rút gọn bằng dấu ba chấm khi không đủ chỗ.
- Đánh dấu đã đọc khi hội thoại mở, cửa sổ đang được xem và tin mới nhất hiển thị
  ở cuối khung tin. Ở nền, mở tìm kiếm/thông tin che khung hoặc quay về danh sách
  mobile không tự đánh dấu đọc. Cursor lưu ở server và giữ sau đăng nhập lại.
- Tab Tất cả chứa bạn bè online/offline; Online lọc bạn đang kết nối. Danh sách
  bạn bè lấy từ SQLite, có cả trên trình duyệt mới và khi chưa có tin nhắn.

Ghi chú là nội dung trong bộ nhớ của cửa sổ hiện tại, không phải lịch sử được
lưu trong SQLite. Reload, đóng trang, mất kết nối hoặc logout sẽ làm mất ghi chú.
Không có tài khoản đăng nhập hoặc dữ liệu tin nhắn giả trong giao diện.

Bấm biểu tượng **Tìm bạn mới**, nhập @bob, **Tìm kiếm** → **Kết bạn**. Bob bấm
**Chấp nhận kết bạn** trên banner hoặc trong danh sách yêu cầu nhận được. Chọn Bob
ở Tất cả để nhắn tin; ô soạn vẫn hoạt động khi Bob offline. Yêu cầu không có hạn
60 giây và không bị hủy khi đóng ứng dụng. Không tự kết bạn khi gửi yêu cầu.

Tin nhắn riêng được lưu trong SQLite ở server. Chọn người đã chat để xem lại,
kể cả khi họ offline hoặc bạn đã reload/logout. Mỗi trang tối đa 20 tin và được
giới hạn theo byte; bấm **Xem tin nhắn cũ hơn** để tải tiếp. Dấu tick xác nhận
đã lưu, không xác nhận đã đọc. Chỉ hai người tham gia đọc được lịch sử của họ.
Server tự thêm bảng lịch sử khi khởi động, giữ nguyên tài khoản hiện có.
Xem [HISTORY.md](HISTORY.md). Tin từ các phiên trước khi triển khai lưu trữ không
thể khôi phục; ghi chú cá nhân vẫn chỉ giữ trong phiên.
Chat nhóm: chọn **Nhóm chat → Tạo nhóm mới**, đặt tên rồi mở **Thông tin nhóm**
để xem thành viên, mời bạn bè (cả offline) và rời nhóm. Người được mời nhận banner,
chọn **Tham gia nhóm** hoặc **Từ chối**. Lời mời giữ qua logout/restart, không hết
hạn 60 giây. Thành viên đọc được toàn bộ lịch sử nhóm, kể cả tin trước khi tham gia.
Tab **Tất cả** chứa cả nhóm và bạn bè, sắp chung theo tin mới nhất. Tin nhóm có tên
người gửi; preview thêm “Bạn: ” hoặc tên người gửi, in đậm tin nhận chưa đọc.
Xem [GROUPS.md](GROUPS.md) về chuyển trưởng nhóm và xóa nhóm khi người cuối rời.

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
- Playwright: 17 tình huống GUI với server C++ và SQLite thật. Kiểm tra đăng nhập,
  hai user online/offline, ghi chú, tìm kiếm, logout, lỗi mật khẩu, phiên trùng,
  mobile, emoji, mất kết nối, giới hạn byte UTF-8 và HTML hiển thị như văn bản.
  Tab đang chọn được kiểm tra độ tương phản khi hệ điều hành dùng chế độ tối/sáng.
  Năm tình huống bạn bè kiểm tra tìm username offline/yêu cầu qua login, từ chối,
  nhắn offline hai chiều và xem lại trên context mới, nhiều bạn/bản nháp riêng,
  không lộ tin sang người khác, Tất cả/Online, mobile và phân trang 22 tin đã lưu.
  Một tình huống kiểm tra thứ tự khi gửi/nhận, gửi cho bạn offline, draft/đang chọn
  không đổi khi dòng di chuyển, làm mới, lọc online và đăng nhập trên context mới.
  Hai bài preview kiểm tra xanh/xám, preview trống/tin nhận/“Bạn: ”, chữ đậm qua
  reload/trình duyệt mới, đọc khi cửa sổ đang xem và không đọc ở danh sách mobile.
- Browser test tự seed database tạm, chọn cổng TCP khả dụng và khởi động UI trên
  5173. Nếu giao diện đang chạy trên 5173, có thể dùng cổng riêng cho kiểm thử:
  `UI_TEST_PORT=5174 npm run test:e2e`.
- Ảnh chụp desktop/mobile nằm trong `ui/artifacts/`, được Git bỏ qua.

Các bài CTest C++ vẫn chạy riêng theo BUILD.md, gồm nghiệp vụ và TCP/CLI chat riêng.
Ba bài nhóm bổ sung kiểm tra tạo nhóm ba người, mời offline, đọc lịch sử qua
đăng nhập lại, chưa đọc, thứ tự chung với tin riêng, chuyển trưởng nhóm, xóa nhóm
và bản nháp/mobile. Heartbeat và demo hai máy chưa nghiệm thu.

## 6. Thành phần

```text
ui/src/App.tsx                Màn hình đăng nhập và workspace
ui/src/components/glass-icon-button.tsx Nút biểu tượng dùng chung: kính, hover/nhấn, active/disabled
ui/src/index.css              Bố cục và phong cách giao diện
ui/src/hooks/use-chat.ts      User, online, bạn bè/yêu cầu, tìm username, ghi chú và lịch sử
ui/src/hooks/use-groups.ts    Nhóm, lời mời, thành viên, lịch sử và trạng thái đọc nhóm
ui/src/components/group-dialog.tsx Tạo nhóm, quản lý thành viên/lời mời và rời nhóm
ui/src/lib/connection.ts      WebSocket, request_id và timeout
ui/src/components/liquid-glass/ Thành phần gốc được cài từ Liquid Glass UI
ui/bridge/                    HTTP static server, WebSocket–TCP, framing
ui/scripts/                   Chạy dev và server kiểm thử
ui/e2e/                       Kiểm thử trình duyệt
```

Liquid Glass được cài bằng shadcn 4.24.1; các file gốc giữ nguyên. UI SDK được
pin đúng phiên bản `0.1.0-beta.13`, các dependency khác được cố định trong
`package.json` và `package-lock.json`. Nguồn và bản quyền ở
[third-party/README.md](../ui/third-party/README.md).
