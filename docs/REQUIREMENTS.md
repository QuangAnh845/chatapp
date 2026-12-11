# Yêu cầu và phạm vi project chat

## 1. Mục tiêu

Ứng dụng chat phục vụ bài tập lớn môn Lập trình mạng, do một người phát triển.
Sản phẩm gồm server và client terminal C++17 chạy trên Linux/Ubuntu WSL2,
trao đổi UTF-8 qua TCP socket POSIX. Đã bổ sung GUI React và bridge WebSocket–TCP
theo yêu cầu giao diện; GUI dùng chung cơ chế xác thực và online của server C++.

Ưu tiên đúng nghiệp vụ, xử lý lỗi mạng và giải thích được các kỹ thuật đã học.
Đây là phạm vi đã chọn để triển khai, không phải danh sách phương án cần chọn lại.

## 2. Trạng thái thực hiện

| Mốc | Nội dung | Trạng thái |
|---|---|---|
| M0 | Yêu cầu, đặc tả giao thức, bộ khung TCP có framing, PING/ECHO và kiểm thử | Có trong bộ mã hiện tại |
| M1 | SQLite, tài khoản mẫu, xác thực, danh sách online | Đã triển khai và kiểm thử tự động |
| M2 | Tìm username, kết bạn, nhắn riêng online/offline và lịch sử | Đã triển khai và kiểm thử TCP/CLI/GUI |
| M3 | Nhóm, lời mời, tham gia, rời và gửi tin nhóm | Đã triển khai, lưu SQLite và kiểm thử TCP/GUI |
| M4 | Heartbeat, kiểm thử đầy đủ, demo LAN và báo cáo | Chưa triển khai |

PING/ECHO ở M0 dùng kiểm tra đường truyền; ECHO trả về chính client gửi,
chưa phải chức năng chuyển tin giữa hai user. Đã có lớp lưu trữ SQLite,
hash/xác minh mật khẩu bằng libsodium, công cụ tạo tài khoản mẫu, worker xác thực,
quản lý phiên, LOGIN/LOGOUT, danh sách/sự kiện online, kết bạn và tin riêng online/offline trên terminal/GUI.
Đã có chat nhóm; heartbeat chưa triển khai. Bằng chứng nghiệm thu M1/M2/M3: [TEST_PLAN.md](TEST_PLAN.md).

## 3. Công nghệ và tổ chức xử lý

| Thành phần | Lựa chọn |
|---|---|
| Ngôn ngữ và build | C++17, CMake |
| Mạng | TCP/IPv4, socket POSIX |
| Server | `poll()`, socket nonblocking, bộ đệm từng kết nối |
| Client | Luồng chính đọc lệnh và gửi; một thread nhận và hiển thị |
| Giao thức | Header độ dài 4 byte network byte order + JSON UTF-8 |
| JSON | nlohmann/json, gói hệ thống `nlohmann-json3-dev` |
| Dữ liệu tài khoản | SQLite, password hash Argon2id bằng libsodium |
| Xác thực ở M1 | Một worker; hàng đợi kết quả và pipe đánh thức vòng lặp mạng |
| Giao diện | Terminal và React 19/Tailwind CSS 4/Liquid Glass qua bridge cục bộ |
| Kiểm thử | CTest, C++ và Python standard library |

Luồng mạng server giữ trạng thái online và là nơi duy nhất đọc/ghi socket client.
Worker lưu trữ tuần tự hóa quan hệ, tin riêng và nhóm trong SQLite; worker xác thực
kiểm tra mật khẩu. Cả hai worker không sở hữu socket. Khi trả kết quả phải kiểm tra
mã phiên kết nối để tránh áp dụng kết quả cho file descriptor đã được tái sử dụng.

Không dùng fork trong phương án chính. Nếu môn học bắt buộc fork hoặc một API
cụ thể khác, phải xác nhận ràng buộc đó trước khi triển khai M1.

## 4. Yêu cầu chức năng và nghiệm thu

| ID | Yêu cầu | Điều kiện nghiệm thu |
|---|---|---|
| FR-01 | Đăng nhập bằng tài khoản tạo sẵn | Đúng mật khẩu được vào; sai mật khẩu bị từ chối; mật khẩu không xuất hiện trong log |
| FR-02 | Một phiên cho mỗi tài khoản | Phiên đăng nhập thứ hai bị từ chối, phiên đầu giữ nguyên |
| FR-03 | Danh sách user online | Sau login nhận danh sách loại chính mình; có cập nhật khi người khác login/logout/mất kết nối |
| FR-04 | Tìm bạn mới và kết bạn | Tìm chính xác @username, gửi yêu cầu, chỉ người nhận chấp nhận/từ chối; hoạt động khi offline |
| FR-05 | Gửi nhận tin riêng | Chỉ bạn bè gửi cho nhau; người offline đọc tin đã lưu khi đăng nhập lại; người ngoài không nhận được |
| FR-06 | Duy trì quan hệ bạn bè | Không mời chat lại; quan hệ và yêu cầu chờ giữ qua logout/restart |
| FR-07 | Thông báo mất kết nối | Cập nhật online/offline khi logout/FIN/reset; vẫn được gửi tin cho bạn offline |
| FR-08 | Chuyển người chat | Chọn bạn khác mà không kết thúc chat, bản nháp và tin riêng không bị lẫn |
| FR-09 | Tạo nhóm | Người tạo trở thành thành viên và chủ nhóm; có group_id do server cấp |
| FR-10 | Mời vào nhóm | Thành viên mời bạn bè online/offline; chỉ người nhận được chấp nhận/từ chối |
| FR-11 | Tham gia nhóm | Chấp nhận lời mời hợp lệ thêm đúng một thành viên; mời không đồng nghĩa tự động thêm |
| FR-12 | Rời nhóm | Người rời không nhận tin mới được xử lý sau thao tác rời; người còn lại được thông báo |
| FR-13 | Gửi tin nhóm | Chỉ thành viên gửi được; tin được chuyển tới các thành viên đang online, gồm người gửi |
| FR-14 | Danh sách nhóm/thành viên | User xem được các nhóm mình tham gia và thành viên từng nhóm đó |
| FR-15 | Quyền chủ nhóm | Chủ nhóm rời thì chuyển cho người vào sớm nhất còn lại; nhóm rỗng bị xóa |

## 5. Quy tắc nghiệp vụ

### 5.1. Tài khoản và phiên

- Tạo 10 tài khoản mẫu bằng `seed_users`; không có tự đăng ký trong phạm vi chính.
- Tài khoản lưu SQLite, mật khẩu chỉ lưu hash theo định dạng libsodium.
- User ID lấy từ phiên đã xác thực; không nhận sender_id do client khai báo.
- Chưa đăng nhập chỉ được dùng thao tác hạ tầng và LOGIN.
- Logout cập nhật offline và đóng socket sau khi xếp phản hồi cuối; giữ quan hệ
  bạn bè, yêu cầu kết bạn và tin nhắn đã lưu.
- Đăng nhập lại nhận trạng thái online, tải danh sách bạn bè/yêu cầu và đọc lịch sử.
  Không replay sự kiện cũ. GUI tải nhóm/lời mời qua GROUP_LIST/GROUP_INVITES;
  trường groups trong phản hồi LOGIN vẫn là [] để giữ tương thích.

### 5.2. Bạn bè và chat riêng

- Theo yêu cầu mới, bỏ lời mời mở chat riêng, trạng thái bận và kết thúc phiên chat.
- Tìm chính xác username, có thể nhập @bob; GUI hiển thị Bob và @bob. Username
  vẫn phân biệt hoa/thường như tài khoản. Tìm được cả người offline.
- Người nhận phải chấp nhận kết bạn mới cho phép gửi tin. Không tự chấp nhận,
  không tự kết bạn với mình. Yêu cầu trùng/giao nhau chỉ có một bản pending.
- Kết bạn, từ chối và tin nhắn chỉ được xác nhận sau commit SQLite.
- Quan hệ và yêu cầu kết bạn giữ qua logout/restart, không có timeout 60 giây.
- Có thể nhắn nhiều bạn đồng thời; người nhận offline vẫn lưu được tin để đọc sau.
- Khi nâng cấp, các cặp có lịch sử tin riêng cũ trở thành bạn bè; giữ nguyên tài khoản
  và tin đã lưu. Chat cũ chưa có tin không được chuyển từ cache trình duyệt.

### 5.3. Nhóm và lời mời

- Thành viên bất kỳ được mời bạn bè online/offline; chưa có chức năng duyệt đơn/kick user.
- Không tự tham gia nhóm khi chưa được mời; không được tự nhận lời mời của người khác.
- Lời mời lưu SQLite, không tự hết hạn hoặc bị hủy khi offline; bị đóng sau
  accept/reject, khi người mời rời hoặc nhóm bị xóa. Quy tắc này thay cho bản dự kiến 60 giây.
- Một cặp (group_id, người nhận) chỉ có một lời mời đang chờ.
- Offline vẫn giữ thành viên và quyền chủ nhóm; rời nhóm mới xóa tư cách thành viên.
- Chủ nhóm rời: chuyển cho thành viên còn lại có thứ tự tham gia sớm nhất,
  kể cả thành viên đó đang offline.
- Rời nhóm không thể thu hồi tin đã nằm trong hàng đợi gửi trước đó.
- Thành viên hiện tại đọc được toàn bộ lịch sử, gồm tin trước khi tham gia.
  Người đã rời không đọc/gửi được; người cuối cùng rời xóa nhóm và lịch sử của nhóm.

### 5.4. Tồn tại và bảo đảm tin nhắn

- SQLite lưu tài khoản, bạn bè, yêu cầu kết bạn, nhóm/thành viên/lời mời,
  tin riêng/tin nhóm và cursor đọc từng người.
- CHAT_HISTORY đọc đúng cặp reader/peer, reader lấy từ phiên đã xác thực.
- PRIVATE_MESSAGE chỉ được gửi giữa bạn bè và chỉ báo thành công sau commit.
  Tick không có nghĩa người nhận đã đọc. Không có read receipt trong phạm vi này.
- Danh sách chat hiện preview tin mới nhất, “Bạn: ” cho tin mình gửi và in đậm tin
  nhận chưa đọc. Cursor được tăng khi tin mới nhất hiển thị trong hội thoại đang
  xem, không tự tăng khi tải nền hay chỉ xem danh sách. Cursor không gửi cho peer.
- Người offline đọc lịch sử khi login; không replay sự kiện hoặc tự retry lệnh ghi.
- Tin nhóm chỉ báo thành công sau commit. Ghi chú ECHO chỉ nằm trong phiên GUI.

## 6. Giới hạn và yêu cầu phi chức năng

| ID | Yêu cầu |
|---|---|
| NFR-01 | 64 kết nối TCP đồng thời; mục tiêu nghiệm thu tải là 20 client |
| NFR-02 | Payload frame 1..65536 byte; độ dài tính bằng byte UTF-8, không phải số ký tự |
| NFR-03 | Nội dung PRIVATE_MESSAGE/GROUP_MESSAGE 1..4096 byte, không chỉ gồm whitespace |
| NFR-04 | Một client chậm không được chặn vòng lặp phục vụ các client khác |
| NFR-05 | Tối đa 1 MiB dữ liệu chưa gửi cho mỗi kết nối; vượt giới hạn thì đóng kết nối đó |
| NFR-06 | JSON lỗi, frame lỗi hoặc ngắt bất thường không làm server crash |
| NFR-07 | Không có data race ở trạng thái nghiệp vụ và phần xuất terminal |
| NFR-08 | BUILD.md có hướng dẫn build/chạy/test từ Ubuntu |
| NFR-09 | Log kết nối/lỗi, không log mật khẩu hoặc toàn bộ request LOGIN |
| NFR-10 | Build với cảnh báo compiler; các bài kiểm thử chạy được bằng CTest |

Các giới hạn nghiệp vụ: tối đa 128 nhóm/server, 16 nhóm/user,
20 thành viên/nhóm. Đếm hợp các lời mời pending của nhóm hoặc người nhận,
đạt 32 thì từ chối mời mới; mỗi nhóm và mỗi người nhận có tối đa 32 pending. Các giới hạn
này giúp danh sách và sự kiện nằm trong kích thước frame đã chọn.

Các timeout dùng đồng hồ monotonic:

- Frame chưa hoàn chỉnh: tối đa 15 giây từ lúc bắt đầu giữ phần chưa đủ.
- Hàng đợi gửi không tiến triển: tối đa 30 giây.
- Heartbeat ở M4: server PING sau mỗi 10 giây, đóng phiên nếu không có PONG hợp lệ
  trong 30 giây kể từ lần kiểm tra hợp lệ gần nhất.

Đã có hai timeout I/O đầu và giới hạn 32 công việc xác thực chưa được lấy kết quả;
vượt giới hạn LOGIN trả LIMIT_EXCEEDED. Đã có giới hạn nhóm; chưa có heartbeat.
Môi trường nghiệm thu là máy cục bộ/LAN. TLS không nằm trong phạm vi chính.

## 7. CLI đã triển khai

```text
/login alice                 # nhập mật khẩu ở dòng riêng, không echo
/find @bob                   # tìm cả người offline, đợi phản hồi lấy user_id
/add @bob                    # gửi yêu cầu kết bạn
/requests                    # xem yêu cầu đến/đã gửi
/accept <friend_request_id>  # người nhận chấp nhận; /reject để từ chối
/friends                     # danh sách bạn bè online/offline
/msg @bob Xin chào!          # gửi trực tiếp, kể cả khi Bob offline
/history <user_id> [before]  # xem tin đã lưu
/online
/logout
```

Dùng /find hoặc /friends trước để phân giải username; /add và /msg cũng nhận
user_id. /chats là alias danh sách bạn bè, hỗ trợ cursor. PING/ECHO, /raw, /help,
/quit vẫn có. Luồng chính là nơi duy nhất ghi socket; thread nhận cập nhật map
username/user_id dưới mutex và in phản hồi/sự kiện JSON.

## 8. Lộ trình và điều kiện hoàn thành

| Tuần | Mốc | Bằng chứng hoàn thành |
|---|---|---|
| 1 | M0 | Build và CTest qua; nhiều client PING/ECHO; xử lý tách/gộp frame |
| 2 | M1 + M2 | A/B/C đăng nhập, xem online, kết bạn A-B/A-C rồi nhắn hai người, gồm lúc offline |
| 3 | M3 + phần heartbeat của M4 | Nhóm ba người, từ chối/chấp nhận, rời nhóm, timeout khi mất mạng |
| 4 | M4 | Kiểm thử lỗi/đồng thời/tải, demo hai máy, báo cáo và hướng dẫn đầy đủ |

Mục tiêu tải sản phẩm cuối: 20 client, mỗi client gửi 5 tin/giây trong 60 giây.
Ghi số request chấp nhận, số sự kiện giao được, độ trễ và cấu hình máy thực tế.
Kiểm thử M0 hiện chạy 20 client x 25 ECHO để kiểm tra routing và tính đồng thời;
không được dùng kết quả đó thay cho kết quả tải chat cuối cùng.

Kịch bản nghiệm thu cuối: đăng nhập A/B/C, kết bạn, chat riêng online/offline và chuyển người, tạo nhóm
và mời, từ chối rồi mời lại, gửi nhóm, rời nhóm, kill một client, ngắt mạng để thử
heartbeat, chạy thử tải. Báo cáo chỉ rõ nơi dùng thread, multiplexing, nonblocking
I/O và cách xử lý partial read/write.

## 9. Ngoài phạm vi

Đăng ký tài khoản, file/ảnh, báo đã đọc cho người gửi/đang nhập, gọi thoại/video,
nhiều phiên đồng thời cho một tài khoản và triển khai Internet.
Không thêm các phần này trước khi hoàn thành và kiểm thử toàn bộ yêu cầu bắt buộc.

GUI React phục vụ đăng nhập, online, bạn bè và tin riêng online/offline đã có của M1/M2.
Ghi chú cá nhân dùng ECHO và bộ nhớ phiên, không thay thế chat riêng của M2.
