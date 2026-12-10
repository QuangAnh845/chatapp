# Lưu trữ và khởi tạo tài khoản

## 1. Trạng thái

Đây là phần lưu trữ tài khoản của M1. Đã có:

- Bảng `users` trong SQLite.
- Thêm và tra cứu tài khoản bằng prepared statement.
- Hash/xác minh mật khẩu bằng Argon2id của libsodium.
- Công cụ `seed_users` tạo 10 tài khoản mẫu.

Server đã sử dụng lớp lưu trữ này qua một worker xác thực. Client có `/login`,
`/logout` và `/online`. Luồng mạng quản lý phiên và phát sự kiện online/offline;
worker chỉ tra cứu và kiểm tra mật khẩu, không sửa trạng thái phiên hoặc ghi socket.

## 2. Khởi tạo dữ liệu

Cài dependency và build theo [BUILD.md](BUILD.md), sau đó chạy từ thư mục gốc repo:

```bash
./build/seed_users
```

Mặc định công cụ tự tạo thư mục cha và file `data/chatapp.sqlite3`.
Đường dẫn được tính từ thư mục làm việc hiện tại. Có thể chỉ định file khác:

```bash
./build/seed_users data/demo.sqlite3
./build/seed_users --help
```

Ví dụ đầu ra cho database mới:

```text
Added 10 demo account(s); kept 0 existing demo account(s).
Database: data/chatapp.sqlite3
```

Chạy lại trên cùng database:

```text
Added 0 demo account(s); kept 10 existing demo account(s).
Database: data/chatapp.sqlite3
```

Exit code 0 nghĩa là thành công; 1 là lỗi mở database, tạo schema, hash hoặc ghi
dữ liệu. Công cụ báo lỗi ra stderr, không in mật khẩu hay hash.

## 3. Tài khoản demo

Mười username:

```text
alice  bob  charlie  david  eve
frank  grace  heidi  ivan  judy
```

Mật khẩu khởi tạo chung: **`Chatapp123!`**. Đây là thông tin công khai cho demo
và kiểm thử bài tập. Mỗi tài khoản được hash riêng với salt ngẫu nhiên, nên các
hash khác nhau dù mật khẩu khởi tạo giống nhau.

Nếu username đã có trong database, seed giữ nguyên ID và hash cũ. Mật khẩu
`Chatapp123!` chỉ áp dụng cho tài khoản được công cụ tạo mới; chạy seed không
reset mật khẩu, xóa tài khoản khác hay ghi đè dữ liệu hiện có.

## 4. Schema và API

| Cột | Kiểu | Quy tắc |
|---|---|---|
| id | TEXT | PRIMARY KEY, NOT NULL; ID ngẫu nhiên do lớp lưu trữ cấp |
| username | TEXT | NOT NULL, UNIQUE, phân biệt hoa/thường |
| password_hash | TEXT | NOT NULL; chuỗi hash đã mã hóa của libsodium |

`id` sẽ được ánh xạ thành `user_id` trong giao thức mạng. Không dùng username
làm khóa phiên, không tạo lại ID khi seed lặp. Schema được tạo bằng
`CREATE TABLE IF NOT EXISTS`; chưa có hệ thống migration cho schema cũ khác cấu trúc.

Quy tắc đầu vào của API:

- Username gồm 3..32 byte ASCII `[a-zA-Z0-9_]`.
- Password dài 8..128 byte. Độ dài tính theo byte, không theo số ký tự.
- Username trùng trả kết quả không thêm mới, không cập nhật mật khẩu cũ.
- Tra cứu username không tồn tại hoặc không hợp lệ trả `std::nullopt`.
- Password sai, quá ngắn/quá dài hoặc hash không hợp lệ trả `false` khi xác minh.

Các API chính:

```cpp
chat::storage::AccountStore accounts("data/chatapp.sqlite3");
auto account = accounts.find_by_username("alice");
auto added = accounts.seed_demo_users();
```

Constructor mở/tạo database và schema; không tự thêm tài khoản mẫu. Thư mục cha
phải tồn tại khi dùng trực tiếp `AccountStore`; CLI seed lo việc tạo thư mục.
Kết nối SQLite thuộc một luồng sử dụng. `AuthWorker` tạo và sử dụng `AccountStore`
ngay trong worker đó; không chia sẻ đối tượng giữa các luồng.

Mỗi công việc có connection_id riêng, không dùng file descriptor làm danh tính.
Kết quả về qua hàng đợi và pipe nonblocking; luồng mạng bỏ kết quả nếu phiên đã
đóng. Tối đa 32 công việc gồm cả việc đang chạy và kết quả chưa được lấy. Khi quá
tải LOGIN nhận LIMIT_EXCEEDED, không chặn vòng lặp mạng.

## 5. Bảo toàn dữ liệu và hash

Seed dùng `BEGIN IMMEDIATE` và chỉ commit khi toàn bộ danh sách xử lý thành công.
Nếu một thao tác lỗi, các tài khoản vừa thêm trong lần chạy đó được rollback.
Tài khoản đã có từ trước vẫn giữ nguyên. SQLite chờ lock tối đa 5 giây trước khi
báo lỗi; không xóa hoặc tạo lại database để xử lý lỗi lock.

Mật khẩu được hash bằng `crypto_pwhash_str_alg` với Argon2id và các tham số
`OPSLIMIT_INTERACTIVE`/`MEMLIMIT_INTERACTIVE`. Chuỗi lưu trong SQLite chứa
thuật toán, tham số và salt; xác minh dùng `crypto_pwhash_str_verify`.
Xem [API password hashing của libsodium](https://doc.libsodium.org/password_hashing/default_phf).

Các câu lệnh có giá trị từ người dùng đều bind tham số qua SQLite prepared
statement. Xem [SQLite prepared statement](https://www.sqlite.org/c3ref/prepare.html)
và [transaction](https://www.sqlite.org/lang_transaction.html).

File `*.sqlite3` cùng các file journal/WAL được `.gitignore` bỏ qua. Không đưa
database được tạo khi chạy vào commit; mỗi máy tự khởi tạo bằng `seed_users`.

## 6. Kiểm thử

```bash
ctest --test-dir build --output-on-failure
```

`accounts` kiểm tra hash/xác minh, salt riêng, giới hạn đầu vào, username phân
biệt hoa/thường và giữ nguyên mật khẩu tùy chỉnh khi seed lại.
`seed_users_integration` dùng database tạm trên file thật để kiểm tra tạo mới,
lặp lại không đổi dữ liệu, bổ sung tài khoản thiếu, rollback khi mô phỏng lỗi,
unique username và đường dẫn lỗi. Kiểm thử không ghi vào database demo của repo.
