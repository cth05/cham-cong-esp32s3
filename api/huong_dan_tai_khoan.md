# Tạo tài khoản và thiết bị trên ThingsBoard Cloud

Người làm: nhóm trưởng hoặc người phụ trách dashboard. Tên nút trên trang có thể khác đôi chút vì ThingsBoard hay cập nhật giao diện.

## 1. Tạo tài khoản

1. Mở https://thingsboard.cloud và chọn khu vực **North America**. Không chọn Europe, vì tài liệu API của nhóm dùng máy chủ North America.
2. Đăng ký bằng email của nhóm trưởng, đặt mật khẩu riêng, không dùng lại mật khẩu khác.
3. Xác nhận email, đăng nhập, chọn gói **Free**. Gói này không cần thẻ ngân hàng. Nếu trang đòi thẻ thì dừng lại, có thể đã chọn nhầm gói.

## 2. Tạo thiết bị

1. Vào **Entities > Devices**, bấm dấu **+**, chọn thêm thiết bị mới.
2. Đặt tên `cua-cham-cong-1`, device profile để `default`.
3. Mở thiết bị vừa tạo, bấm **Copy access token**.
4. Lưu token vào nơi riêng của nhóm. **Không gửi token vào nhóm chat, không chụp màn hình có token.** Ai có token là giả làm thiết bị được.

## 3. Nhập cấu hình mẫu

Trong thiết bị, mở tab **Attributes**, chọn **Shared attributes**, thêm bốn thuộc tính kiểu **JSON**:

| Tên | Giá trị |
|---|---|
| `nhanVien` | `{"NV01": "Nguyễn Văn An", "NV02": "Trần Thị Bình", "NV03": "Lê Văn Cường"}` |
| `lichVaoCua` | `{"phienBan": 1, "macDinh": [{"ngay": [1, 2, 3, 4, 5], "tu": "07:30", "den": "18:00"}], "rieng": {}}` |
| `gioLam` | `{"vao": "08:00", "ra": "17:00", "treToiDa": 5, "rieng": {}}` |
| `cauHinh` | `{"tuKhoaSau": 5, "soLanSaiToiDa": 3, "nguongMat": 0.5, "denTatSau": 30}` |

## 4. Kiểm tra ba điều tài liệu không ghi rõ

| Kiểm tra | Cách xem | Nếu không có |
|---|---|---|
| Tạo vai trò riêng | Tìm mục **Roles** trong phần Customers & users hoặc Security, thử thêm một vai trò | Dùng vai trò mặc định; thiết bị vẫn chặn lệnh không có mật khẩu |
| Widget tùy chỉnh | Vào thư viện widget, thử tạo widget mới | Phải đổi cách làm trang nhập mật khẩu |
| Xuất CSV | Thêm widget bảng dữ liệu vào một dashboard, xem có nút xuất không | Lấy dữ liệu bằng REST API |

Ghi lại kết quả có hay không cho từng mục.

## 5. Chuẩn bị Wi-Fi

ESP32-S3 chỉ bắt được Wi-Fi **2,4 GHz**. Mạng trường có trang đăng nhập thường không dùng được. Khi demo nên phát Wi-Fi từ điện thoại, nhớ bật băng tần 2,4 GHz.
