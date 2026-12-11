# Trò chuyện nhóm

Nhóm dùng chung TCP framing, phiên đăng nhập và worker SQLite với tin riêng.
Không cần server hoặc tài khoản mới. Build lại server, dừng bản cũ bằng Ctrl+C,
chạy lại với cùng database; schema được thêm tự động, giữ tài khoản, bạn bè và tin riêng.

## Sử dụng trên giao diện

1. Đăng nhập, kết bạn bằng username nếu chưa có bạn bè.
2. Chọn **Nhóm chat → Tạo nhóm mới**, nhập tên (tối đa 128 byte UTF-8).
3. Mở **Thông tin nhóm** ở góc trên phải hoặc **Thành viên và lời mời** trong bảng thông tin.
4. Bấm **Mời** cạnh bạn bè. Người nhận được banner **Tham gia nhóm / Từ chối**.
   Nếu offline, họ thấy lời mời sau khi đăng nhập. Mời không tự thêm người vào nhóm.
5. Nhắn tin, chèn emoji, tìm nội dung đã tải hoặc tải thêm tin cũ như chat riêng.
   Tin nhận có tên người gửi. Tab Tất cả trộn nhóm và tin riêng theo tin mới nhất.
6. **Thông tin nhóm → Rời nhóm → Xác nhận rời nhóm** để rời.

Lời mời không tự hết hạn và không mất khi offline, khác thiết kế dự kiến 60 giây
ban đầu. Người nhận phải tự chấp nhận; người khác không được trả lời thay.
Thành viên bất kỳ được mời bạn bè của chính mình, kể cả khi họ offline.

## Quy tắc lưu trữ và quyền

- Nhóm, thành viên, chủ nhóm, lời mời, tin và cursor đọc lưu trong SQLite.
- Thành viên offline vẫn ở trong nhóm. Tin chỉ phát event tới phiên online;
  người offline đọc lại GROUP_HISTORY khi trở lại, không replay event cũ.
- Thành viên hiện tại đọc được toàn bộ lịch sử, gồm tin trước lúc tham gia.
- Rời nhóm mất quyền đọc/gửi/mời. Nếu được mời và tham gia lại sẽ đọc được lịch sử còn lưu.
- Chủ nhóm rời chuyển quyền cho người tham gia sớm nhất còn lại, kể cả người offline.
- Người cuối rời xóa nhóm, lời mời, lịch sử và metadata hoạt động của nhóm.
  Giao diện nêu rõ điều này trước bước xác nhận.
- Lời mời pending bị hủy khi người mời rời hoặc nhóm bị xóa.
- Tối đa 128 nhóm/server, 16 nhóm/user, 20 thành viên/nhóm.
  Đếm hợp pending của nhóm hoặc target; đạt 32 thì không nhận lời mời mới.
- Tin tối đa 4096 byte; lịch sử mỗi trang tối đa 20 tin, giảm theo dung lượng JSON.
- Cursor đọc chỉ tăng, chỉ actor được cập nhật và tin phải thuộc nhóm mình đang tham gia.
  Preview in đậm khi tin cuối do người khác gửi và chưa đọc; tải nền không đánh dấu đọc.

## Client terminal

```text
/gcreate Nhóm học mạng
/groups
/gmembers <group_id>
/find @bob
/ginvite <group_id> @bob
```

Bob dùng `/ginvites`, `/gaccept <invite_id>` hoặc `/greject <invite_id>`.
Hai người cần là bạn bè để gửi lời mời. Sau khi tham gia:

```text
/gmsg <group_id> Xin chào cả nhóm!
/ghistory <group_id>
/ghistory <group_id> <next_before>
/gleave <group_id>
```

CLI in JSON response/event để quan sát giao thức. `/gleave` thực hiện ngay;
đặc biệt người cuối cùng rời sẽ xóa nhóm và lịch sử.

## Kiến trúc và kiểm tra

`server/storage/groups.cpp` kiểm tra quyền theo actor của phiên server và xử lý
transaction trên HistoryWorker. Không đưa SQLite hoặc disk I/O vào vòng poll.
Tất cả thay đổi và tin đều commit trước ack/event. Giới hạn hàng đợi và snapshot
connection ID dùng chung cơ chế của lịch sử riêng.

Các bảng: chat_groups, group_members (thứ tự tham gia và last_read_seq),
group_invites, group_messages; message_activity cấp thứ tự tăng chung cho cả tin
riêng và tin nhóm. Migration group_activity_v1 thêm hoạt động cho tin riêng cũ
đúng một lần, giữ nguyên history_id và cursor hiện có.

```bash
ctest --test-dir build -R groups --output-on-failure
cd ui
UI_TEST_PORT=5174 npm run test:e2e -- groups.spec.ts
```

Các bài dùng SQLite tạm và server C++ thật, không sửa dữ liệu demo.
Chi tiết request/result/event: [PROTOCOL.md](PROTOCOL.md).
