# Chấm công và kiểm soát ra vào bằng vân tay, khuôn mặt – ESP32-S3 + ThingsBoard

Cửa chấm công cho văn phòng nhỏ. Nhân viên chấm công bằng **vân tay**, **khuôn mặt** (nhận diện ngay trên ESP32-S3) hoặc **mật khẩu trên điện thoại** qua Wi-Fi nội bộ. Cửa mở bằng servo ở một bo ESP32 riêng. Quản trị viên quản lý nhân viên, lịch vào cửa, giờ làm và xem chuyên cần trên **ThingsBoard Cloud**.

```
 Nhân viên: vân tay · khuôn mặt · bàn phím · điện thoại (Wi-Fi)
        |
 [ESP32-S3: camera, vân tay, LCD, phím, PIR, đèn, còi] <== MQTT TLS ==> [ThingsBoard Cloud] <== trình duyệt ==> Quản trị viên
        |  UDP 4210 trong LAN: "MO 7" / "DONG" / "TT"
 [ESP32 WROOM] --> servo khóa cửa
```

Bo S3 tự quyết định chấm công và mở cửa, nên mất Internet vẫn chạy; sự kiện được lưu lại và gửi bù lên ThingsBoard khi có mạng.

## 1. Linh kiện và nối dây

| Linh kiện | Nối vào |
|---|---|
| ESP32-S3 N16R8 + camera OV3660 | Bo chính, camera cắm cáp dẹt |
| Cảm biến vân tay AS608 (JM-101B) | S3: RX GPIO 39, TX GPIO 42, 3V3 |
| LCD 1602 I²C (0x26) + bàn phím 4×3 qua PCF8574 (0x20) | S3: SDA 41, SCL 40 |
| Cảm biến PIR HC-SR501 (jumper H) | S3: GPIO 14, nguồn 5 V |
| Đèn LED trắng 5 V, còi active (qua transistor S8050) | S3: GPIO 2 (đèn), GPIO 47 (còi) |
| Nút xanh (tắt còi), nút BOOT trên bo (bật/tắt đèn) | S3: GPIO 21, GPIO 0 |
| ESP32 WROOM + servo SG90 | Servo vào GPIO 14 của WROOM, nguồn 5 V riêng |
| Adapter 5 V | Servo, đèn, PIR; **GND chung** với hai bo |

| Sơ đồ nối chân | Sơ đồ nguồn |
|---|---|
| ![Sơ đồ nối chân](so_do/so_do_noi_chan.png) | ![Sơ đồ nguồn](so_do/so_do_nguon.png) |

Bảng chân chi tiết ở [`checklist_linh_kien.md`](checklist_linh_kien.md); sơ đồ hàn mạch ở [`so_do/so_do_han_mach.html`](so_do/so_do_han_mach.html); thứ tự dây cảm biến vân tay ở [`so_do/jm101b_thu_tu_day.png`](so_do/jm101b_thu_tu_day.png).

## 2. Cài đặt lần đầu

### 2.1. ThingsBoard
1. Tạo tài khoản ThingsBoard Cloud và thiết bị `cua-cham-cong-1` (hướng dẫn: [`api/huong_dan_tai_khoan.md`](api/huong_dan_tai_khoan.md)). Copy **access token** của thiết bị.
2. Vào **Widgets library**, nhập `dashboard/widget_cham_cong.json`. Vào **Dashboards**, nhập `dashboard/dashboard_quan_tri.json` và `dashboard/dashboard_chuyen_can.json`.

### 2.2. File cấu hình trên máy tính
Tạo `config.json` ở thư mục gốc (file này **không có trong repo** và không được commit):

```json
{ "accesstoken": "<token thiết bị>", "wifi_ssid": "<tên Wi-Fi>", "wifi_password": "<mật khẩu Wi-Fi>" }
```

### 2.3. Nạp firmware
Cần ESP-IDF v5.5. Sửa đường dẫn ESP-IDF trong `firmware/idf.ps1` cho đúng máy, rồi chạy trong thư mục `firmware` (đổi COM theo máy):

```powershell
.\idf.ps1 cham_cong -p COM7 flash
.\idf.ps1 khoa_cua -p COM9 flash
```

Có thể dùng VS Code: mở `firmware/cham_cong` hoặc `firmware/khoa_cua`, chọn **Terminal → Run Task → Build / Flash / Monitor**.

### 2.4. Cài Wi-Fi và token
Cắm cả hai bo vào máy tính, chạy lần lượt:

```powershell
firmware\noi_wifi.bat
firmware\cham_cong\bang_lenh.bat
```

- `noi_wifi.bat` cài Wi-Fi cho hai bo, báo địa chỉ bo khóa cửa cho bo S3 và in địa chỉ IP của hai bo.
- `bang_lenh.bat` cài token ThingsBoard vào bo S3; gõ `tt` để xem trạng thái.

Sau đó hai bo chạy độc lập, chỉ cần cấp điện.

### 2.5. Thông tin ban đầu trên dashboard Quản trị
1. Thêm nhân viên (mã dạng `NV05` và họ tên).
2. Đặt mật khẩu cho từng nhân viên (6–8 chữ số) và đổi mật khẩu quản trị (mặc định `123456`).
3. Chọn lịch vào cửa và giờ làm, bấm **Lưu và gửi xuống thiết bị**.
4. Đăng ký vân tay, khuôn mặt cho từng người (xem mục 4).

## 3. Chấm công hằng ngày

Lượt đầu trong ngày là **giờ vào**, lượt sau là **giờ ra**. Cửa mở vài giây rồi tự đóng. Ngoài lịch vào cửa thì bị từ chối.

| Cách | Làm thế nào |
|---|---|
| Vân tay | Đặt ngón tay đã đăng ký lên cảm biến. Phải nhấc tay ra mới quét lại |
| Khuôn mặt | Bấm `*` trên bàn phím, nhìn thẳng camera (tối đa khoảng 10 giây) |
| Điện thoại | Vào cùng Wi-Fi, mở `http://<IP bo S3>/`, nhập mã nhân viên và mật khẩu |

**Bàn phím:**
- Nhập mật khẩu quản trị rồi bấm `#`: mở cửa (không tính chấm công).
- `*` khi chưa nhập gì: quét mặt. `*` khi đang nhập: xóa một số.
- `#` khi chưa nhập và cửa đang mở: đóng cửa ngay. Giữ `#` 3 giây: xem lại IP của bo.

**Màn hình xem tại cửa:** `http://<IP bo S3>/camera` hiện hình camera, người vừa chấm công, trạng thái cửa, đèn, PIR. Trang này chỉ để xem, không sửa được gì.

**Đèn, còi, nút:**
- PIR thấy người thì bật đèn; hết người 30 giây thì tắt. Nút **BOOT** trên bo S3 bật/tắt đèn bằng tay.
- Còi: 1 tiếng ngắn là đúng, 3 tiếng ngắn là sai, 1 tiếng dài là ngoài lịch, 2 tiếng ngắn là bo khóa cửa không trả lời.
- Sai 3 lần liên tiếp thì **thiết bị bị khóa** và còi kêu liên tục. Nút **xanh** chỉ tắt còi; mở khóa thiết bị trên dashboard Quản trị.

## 4. Quản trị trên ThingsBoard

**Dashboard Quản trị**

| Khung | Việc làm được |
|---|---|
| Trạng thái cửa | Xem bo trực tuyến, cửa đóng/mở, khóa. **Mở cửa từ xa**, **Khóa cửa**, **Mở khóa thiết bị**, **Đổi mật khẩu quản trị** |
| Nhân viên | Thêm, xóa nhân viên; **Đặt mật khẩu**; **Vân tay**, **Khuôn mặt** để đăng ký. Bấm đăng ký xong, người đó làm theo hướng dẫn trên LCD trong 30 giây |
| Lịch vào cửa và giờ làm | Chọn ngày, khung giờ được vào; giờ vào, giờ ra, số phút cho trễ |
| Cấu hình thiết bị | Cửa tự đóng sau, số lần sai tối đa, ngưỡng khuôn mặt, đèn tắt sau, PIR kẹt sau |
| Lịch sử | Lọc theo ngày, nhân viên, kết quả; **Xuất CSV** |

**Dashboard Chuyên cần:** số người đã đến hôm nay, số lượt đi muộn, về sớm; bảng theo ngày hoặc theo tuần; cảnh báo đi muộn; **Xuất CSV**.

**Cảnh báo** (biểu tượng chuông): Thiết bị bị khóa, Mất kết nối khóa cửa, Nhân viên đi muộn, PIR kẹt.

**Chỉnh nhanh không cần nạp lại firmware:** khung **Cấu hình thiết bị** trên dashboard Quản trị (nhập số, bấm **Lưu và gửi xuống thiết bị**; nhập ngoài khoảng thì báo lỗi, không gửi). Cũng sửa được tay ở thiết bị `cua-cham-cong-1` → **Attributes** → **Shared attributes** → `cauHinh`:

| Khóa | Mặc định | Ý nghĩa |
|---|---|---|
| `tuKhoaSau` | 5 | Cửa tự đóng sau bao nhiêu giây |
| `soLanSaiToiDa` | 3 | Sai bao nhiêu lần thì khóa thiết bị |
| `nguongMat` | 0.5 | Ngưỡng giống khuôn mặt; cao hơn thì khó nhận nhầm hơn |
| `denTatSau` | 30 | Hết người bao nhiêu giây thì tắt đèn |
| `pirKetSau` | 120 | PIR báo có người liên tục bao nhiêu giây thì coi là kẹt |

## 5. Thư mục

| Thư mục | Nội dung |
|---|---|
| `firmware/cham_cong` | Firmware bo ESP32-S3: camera và nhận diện mặt (ESP-DL), vân tay, LCD, bàn phím, PIR, đèn, còi, MQTT, trang web nội bộ |
| `firmware/khoa_cua` | Firmware bo ESP32 WROOM: nhận lệnh UDP, quay servo, tự đóng cửa |
| `firmware/idf.ps1`, `noi_wifi.*` | Build và nạp; cài Wi-Fi cho hai bo |
| `dashboard` | Widget và hai dashboard ThingsBoard; `tao_dashboard.py` tạo lại JSON sau khi sửa widget |
| `api` | Đặc tả giao tiếp thiết bị – ThingsBoard; hướng dẫn tạo tài khoản |
| `gia_lap` | Bản Python của logic chấm công, chạy thay bo thật để thử dashboard |
| `demo_pc` | Thử nhận diện khuôn mặt và PIR trên máy tính |
| `so_do` | Sơ đồ nối chân, sơ đồ nguồn, sơ đồ hàn mạch |

## 6. Lưu ý

- Bản này **chủ động không làm bảo mật** ngoài TLS của kênh MQTT: mật khẩu lưu dạng chữ, lệnh từ dashboard và lệnh UDP tới bo khóa cửa không xác thực, trang trên bo dùng HTTP. Chỉ dùng trong mạng tin cậy, cho mục đích học tập.
- Không commit `config.json`: ai có token đều giả làm thiết bị được.
