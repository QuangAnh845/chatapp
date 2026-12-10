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
| M2 | Mời chat riêng, gửi tin, kết thúc và chuyển người chat | Đã triển khai và kiểm thử TCP/CLI/GUI |
| M3 | Nhóm, lời mời, tham gia, rời và gửi tin nhóm | Chưa triển khai |
| M4 | Heartbeat, kiểm thử đầy đủ, demo LAN và báo cáo | Chưa triển khai |

PING/ECHO ở M0 dùng kiểm tra đường truyền; ECHO trả về chính client gửi,
chưa phải chức năng chuyển tin giữa hai user. Đã có lớp lưu trữ SQLite,
hash/xác minh mật khẩu bằng libsodium, công cụ tạo tài khoản mẫu, worker xác thực,
quản lý phiên, LOGIN/LOGOUT, danh sách/sự kiện online và chat riêng trên terminal/GUI.
Nhóm và heartbeat chưa được triển khai. Bằng chứng nghiệm thu M1/M2: [TEST_PLAN.md](TEST_PLAN.md).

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

Luồng mạng server là nơi duy nhất sửa trạng thái online, chat riêng và nhóm,
đồng thời là nơi duy nhất đọc/ghi socket client. Worker xác thực không sở hữu
socket, không sửa trạng thái nghiệp vụ. Khi trả kết quả phải kiểm tra mã phiên
kết nối để tránh áp dụng kết quả cho file descriptor đã được tái sử dụng.

Không dùng fork trong phương án chính. Nếu môn học bắt buộc fork hoặc một API
cụ thể khác, phải xác nhận ràng buộc đó trước khi triển khai M1.

## 4. Yêu cầu chức năng và nghiệm thu

| ID | Yêu cầu | Điều kiện nghiệm thu |
|---|---|---|
| FR-01 | Đăng nhập bằng tài khoản tạo sẵn | Đúng mật khẩu được vào; sai mật khẩu bị từ chối; mật khẩu không xuất hiện trong log |
| FR-02 | Một phiên cho mỗi tài khoản | Phiên đăng nhập thứ hai bị từ chối, phiên đầu giữ nguyên |
| FR-03 | Danh sách user online | Sau login nhận danh sách loại chính mình; có cập nhật khi người khác login/logout/mất kết nối |
| FR-04 | Mời trò chuyện riêng | Người nhận được chấp nhận hoặc từ chối; người offline/bận không bị mở chat mới |
| FR-05 | Gửi nhận tin riêng | Hai client trên hai máy trao đổi được văn bản tiếng Việt; người thứ ba không nhận được |
| FR-06 | Kết thúc chat riêng | Một bên kết thúc, cả hai nhận sự kiện và trở về rảnh; tài khoản vẫn online |
| FR-07 | Thông báo mất kết nối | Peer được thông báo khi bên kia logout, đóng ứng dụng, lỗi socket hoặc hết heartbeat |
| FR-08 | Chuyển người chat | A kết thúc với B rồi mời C; B nhận thông báo kết thúc; C có quyền từ chối |
| FR-09 | Tạo nhóm | Người tạo trở thành thành viên và chủ nhóm; có group_id do server cấp |
| FR-10 | Mời vào nhóm | Thành viên mời user online; chỉ người nhận được chấp nhận/từ chối |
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
- Logout kết thúc chat riêng, hủy lời mời liên quan, cập nhật offline và đóng socket
  sau khi xếp phản hồi cuối vào hàng đợi gửi.
- Đăng nhập lại nhận nhóm đang tham gia và trạng thái online hiện tại; không khôi
  phục cuộc trò chuyện riêng đã kết thúc hoặc phát lại tin lúc offline.

### 5.2. Chat riêng

Mỗi user tối đa một cuộc trò chuyện riêng hoặc một yêu cầu chat đang chờ.
Lời mời đang chờ giữ chỗ cho cả hai user; user khác mời một trong hai nhận BUSY.

```text
RẢNH -> CHỜ_PHẢN_HỒI -> ĐANG_CHAT -> RẢNH
                    -> RẢNH (từ chối/hủy/hết hạn/offline)
```

- Chỉ mở chat sau khi người nhận chấp nhận; không tự động chấp nhận.
- Lời mời hết hạn sau 60 giây nếu chưa được trả lời.
- Người gửi được hủy lời mời đang chờ; người nhận được từ chối.
- Hai lời mời giao nhau được xử lý theo thứ tự server nhận; yêu cầu sau nhận BUSY.
- Chuyển chat là quy trình phía client: CHAT_END, đợi thành công, rồi CHAT_REQUEST.
  Nếu người mới từ chối thì user vẫn ở trạng thái rảnh.
- Thao tác kết thúc hoặc ngắt kết nối chỉ phát sự kiện kết thúc một lần.
- User vẫn có thể nhận/gửi tin nhóm khi đang chat riêng.

### 5.3. Nhóm và lời mời

- Thành viên bất kỳ được mời user online; chưa có chức năng duyệt đơn/kick user.
- Không tự tham gia nhóm khi chưa được mời; không được tự nhận lời mời của người khác.
- Lời mời có hạn 60 giây, bị hủy nếu một bên offline, người mời rời nhóm,
  người nhận đã trở thành thành viên hoặc nhóm bị xóa.
- Một cặp (group_id, người nhận) chỉ có một lời mời đang chờ.
- Offline vẫn giữ thành viên và quyền chủ nhóm; rời nhóm mới xóa tư cách thành viên.
- Chủ nhóm rời: chuyển cho thành viên còn lại có thứ tự tham gia sớm nhất,
  kể cả thành viên đó đang offline.
- Rời nhóm không thể thu hồi tin đã nằm trong hàng đợi gửi trước đó.

### 5.4. Tồn tại và bảo đảm tin nhắn

- SQLite lưu tài khoản và tin nhắn chat riêng theo yêu cầu bổ sung lưu lịch sử.
- Nhóm, thành viên, lời mời và phiên chat đang hoạt động nằm trong RAM, mất khi server restart.
- Lịch sử tin riêng được tải lại sau login bằng CHAT_LIST/CHAT_HISTORY. Không giao tin offline
  hoặc tự khôi phục phiên chat đang hoạt động; muốn gửi tiếp cần lời mời mới.
- RESPONSE thành công nghĩa là server đã kiểm tra và chấp nhận xử lý;
  không đồng nghĩa người nhận đã đọc hoặc ứng dụng người nhận đã nhận.
- Với PRIVATE_MESSAGE, server chỉ trả thành công/phát sự kiện sau khi SQLite commit.
- Client chỉ hiển thị tin đã gửi khi nhận sự kiện tin nhắn từ server để tránh in trùng.
- Không tự động retry lệnh thay đổi trạng thái khi mất kết nối vì chưa có deduplication.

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

Các giới hạn nghiệp vụ khi triển khai: tối đa 128 nhóm/server, 16 nhóm/user,
20 thành viên/nhóm, 32 lời mời nhóm đang chờ cho một người nhận. Các giới hạn
này giúp danh sách và sự kiện nằm trong kích thước frame đã chọn.

Các timeout dùng đồng hồ monotonic:

- Frame chưa hoàn chỉnh: tối đa 15 giây từ lúc bắt đầu giữ phần chưa đủ.
- Hàng đợi gửi không tiến triển: tối đa 30 giây.
- Heartbeat ở M4: server PING sau mỗi 10 giây, đóng phiên nếu không có PONG hợp lệ
  trong 30 giây kể từ lần kiểm tra hợp lệ gần nhất.

Đã có hai timeout I/O đầu và giới hạn 32 công việc xác thực chưa được lấy kết quả;
vượt giới hạn LOGIN trả LIMIT_EXCEEDED. Chưa có heartbeat hay giới hạn nhóm.
Môi trường nghiệm thu là máy cục bộ/LAN. TLS không nằm trong phạm vi chính.

## 7. CLI sản phẩm cuối

```text
/login alice            # nhập mật khẩu riêng, không echo ra terminal
/online
/chat bob
/accept cr1
/reject cr1
/msg Xin chào
/end
/switch charlie
/group-create nhom-btl
/group-list
/group-invite g1 bob
/group-accept gi1
/group-reject gi1
/group-members g1
/group-msg g1 Chào cả nhóm
/group-leave g1
/help
/logout
/quit
```

CLI hiện có thêm `/login <username>`, `/logout`, `/online` bên cạnh các lệnh M0
`/ping`, `/echo <text>`, `/raw <JSON>`, `/help`, `/quit`.
Client in thông điệp JSON để quan sát giao thức. Mutex chống các dòng chương trình
in chồng nhau; chưa có thư viện biên tập dòng nên thông báo vẫn có thể chen vào
dòng người dùng đang gõ.

## 8. Lộ trình và điều kiện hoàn thành

| Tuần | Mốc | Bằng chứng hoàn thành |
|---|---|---|
| 1 | M0 | Build và CTest qua; nhiều client PING/ECHO; xử lý tách/gộp frame |
| 2 | M1 + M2 | A/B/C đăng nhập, xem online, chat A-B rồi chuyển A-C |
| 3 | M3 + phần heartbeat của M4 | Nhóm ba người, từ chối/chấp nhận, rời nhóm, timeout khi mất mạng |
| 4 | M4 | Kiểm thử lỗi/đồng thời/tải, demo hai máy, báo cáo và hướng dẫn đầy đủ |

Mục tiêu tải sản phẩm cuối: 20 client, mỗi client gửi 5 tin/giây trong 60 giây.
Ghi số request chấp nhận, số sự kiện giao được, độ trễ và cấu hình máy thực tế.
Kiểm thử M0 hiện chạy 20 client x 25 ECHO để kiểm tra routing và tính đồng thời;
không được dùng kết quả đó thay cho kết quả tải chat cuối cùng.

Kịch bản nghiệm thu cuối: đăng nhập A/B/C, chat riêng và chuyển người, tạo nhóm
và mời, từ chối rồi mời lại, gửi nhóm, rời nhóm, kill một client, ngắt mạng để thử
heartbeat, chạy thử tải. Báo cáo chỉ rõ nơi dùng thread, multiplexing, nonblocking
I/O và cách xử lý partial read/write.

## 9. Ngoài phạm vi

Đăng ký tài khoản, file/ảnh, lịch sử, tin offline, đã đọc/đang nhập,
gọi thoại/video, đồng bộ nhiều thiết bị, khôi phục sau restart và triển khai Internet.
Không thêm các phần này trước khi hoàn thành và kiểm thử toàn bộ yêu cầu bắt buộc.

GUI React được bổ sung theo yêu cầu riêng, phục vụ các chức năng đã có của M1.
Ghi chú cá nhân dùng ECHO và bộ nhớ phiên, không thay thế chat riêng của M2.
