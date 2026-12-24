# API giữa thiết bị chấm công và ThingsBoard Cloud

Phiên bản 2, ngày 24/12/2026. Firmware, dashboard và luật cảnh báo đều theo tài liệu này. Muốn đổi tên trường hay tên lệnh thì sửa ở đây trước.

Khác phiên bản 1 (firmware theo phiên bản này là `0.3.0`):

- Bỏ toàn bộ phần HMAC và PBKDF2 (`muoi`, `thachThuc`, `xacThuc`, `khoaMoi`, lỗi `thach_thuc_cu`).
- Mật khẩu đặt bằng thuộc tính dùng chung mới `matKhau`, so dạng chữ ngay trên bo (mục 3, mục 5). Bỏ lệnh `datMatKhau`.
- Nhân viên mở cửa bằng trang Wi-Fi trên bo, phương thức mới `wifi`, có tính giờ công (mục 2). Bỏ dashboard Mở cửa và tài khoản Nhân viên.
- RPC chỉ còn lệnh của quản trị viên, không cần mật khẩu (mục 4).

Mục nào ghi **(cần thử)** là tài liệu ThingsBoard không nói rõ, phải kiểm tra trên tài khoản thật.

## 1. Kết nối

| Mục | Giá trị |
|---|---|
| Máy chủ | `mqtt.thingsboard.cloud` (khu vực North America, trang web `thingsboard.cloud`) |
| Cổng | 8883, MQTT 3.1.1 qua TLS |
| Chứng chỉ | Kiểm tra bằng bộ CA có sẵn trong ESP-IDF (`esp_crt_bundle_attach`) |
| Thiết bị | `cua-cham-cong-1` |
| Username | Access token của thiết bị |
| Password | Để trống |
| QoS | 1 cho sự kiện, 0 cho trạng thái, thuộc tính và trả lời lệnh |
| Giữ kết nối | 60 giây |

Trạng thái và thuộc tính không dùng QoS 1, vì sau khi nối lại, thư viện MQTT gửi lại bản cũ và bản cũ sẽ đè lên bản mới. Mỗi lần kết nối, thiết bị gửi lại toàn bộ trạng thái và thuộc tính nên không bị thiếu.

Thiết bị đồng bộ giờ qua Internet (SNTP) xong mới kết nối MQTT, vì cần giờ đúng để kiểm tra hạn của chứng chỉ TLS.

Access token và mật khẩu Wi-Fi nằm trong `config.json`, được nạp vào bo bằng `firmware/cham_cong/bang_lenh.bat`, không nằm trong mã nguồn.

| Việc | Topic | Chiều |
|---|---|---|
| Gửi sự kiện, trạng thái | `v1/devices/me/telemetry` | Thiết bị gửi |
| Gửi thuộc tính của thiết bị | `v1/devices/me/attributes` | Thiết bị gửi |
| Nhận thay đổi cấu hình | `v1/devices/me/attributes` | Thiết bị nhận |
| Xin cấu hình lúc khởi động | `v1/devices/me/attributes/request/{id}` | Thiết bị gửi |
| Nhận cấu hình đã xin | `v1/devices/me/attributes/response/+` | Thiết bị nhận |
| Nhận lệnh | `v1/devices/me/rpc/request/+` | Thiết bị nhận |
| Trả lời lệnh | `v1/devices/me/rpc/response/{id}` | Thiết bị gửi |

Thứ tự khi vừa kết nối: đăng ký nhận ba topic ở trên, xin cấu hình, gửi thuộc tính của thiết bị, gửi bù sự kiện, rồi mới gửi sự kiện mới.

## 2. Sự kiện (thiết bị gửi lên)

Mỗi lần xác thực hoặc điều khiển tạo một sự kiện. `ts` là thời điểm xảy ra, tính bằng mili giây UTC, không phải thời điểm gửi.

```json
{
  "ts": 1797382980000,
  "values": {
    "stt": 1024,
    "suKien": "xac_thuc",
    "maNV": "NV03",
    "phuongThuc": "khuon_mat",
    "ketQua": "thanh_cong",
    "gioCong": "dung_gio"
  }
}
```

| Trường | Giá trị |
|---|---|
| `stt` | Số thứ tự tăng dần, lưu trong flash, không quay về 0 khi khởi động lại |
| `suKien` | `xac_thuc`, `dieu_khien`, `dang_ky`, `khoa_thiet_bi`, `mo_khoa_thiet_bi` |
| `maNV` | Mã nhân viên, `ADMIN`, hoặc chuỗi rỗng khi không biết là ai |
| `phuongThuc` | `van_tay`, `khuon_mat`, `wifi` (trang mở cửa trên bo), `ban_phim`, `web` (lệnh RPC từ dashboard). `nut_nhan` bỏ từ phiên bản 2: nút xanh chỉ tắt còi, không sinh sự kiện |
| `ketQua` | `thanh_cong`, `sai`, `tu_choi_ngoai_lich`, `tu_choi_dang_khoa`, `tu_choi_chua_co_gio`, `het_gio_cho` |
| `gioCong` | `dung_gio`, `di_muon`, `ve_som`, `khong_tinh` |

Quy định:

- `gioCong` chỉ khác `khong_tinh` khi `phuongThuc` là `van_tay`, `khuon_mat` hoặc `wifi` **và** `ketQua` là `thanh_cong`. Mở cửa bằng lệnh RPC (`web`) hay mật khẩu quản trị trên bàn phím không phải là chấm công.
- Khi chưa có giờ (vừa bật nguồn mà không có mạng), thiết bị không xét được lịch nên từ chối nhân viên với `tu_choi_chua_co_gio`. Mật khẩu quản trị trên bàn phím vẫn mở được cửa. Các sự kiện lúc này được tính lại `ts` khi có giờ. Nếu mất điện trước khi có giờ thì chúng mang giờ bật nguồn của lần sau, tức là chỉ gần đúng.
- Hai sự kiện không được trùng `ts`. Nếu trùng, sự kiện sau cộng thêm 1 ms.
- Gửi lại một sự kiện phải giữ nguyên `ts` và `stt`. Cùng khóa và cùng `ts` thì bản gửi lại đè lên bản cũ, nên không sinh dòng trùng. Đã thử ngày 16/12/2026: gửi hai lần cùng một loạt sự kiện, bảng lịch sử không có dòng trùng.
- Khi gửi bù, gửi từng sự kiện một và chờ xác nhận rồi mới gửi tiếp. Gói Free giới hạn 100 điểm dữ liệu mỗi giây cho một thiết bị; gửi dồn thì ThingsBoard ngắt kết nối và mất dữ liệu (đã gặp khi thử ngày 16/12/2026).
- Chỉ xóa sự kiện khỏi hàng đợi sau khi nhận được xác nhận QoS 1. Hàng đợi tối đa 200 sự kiện, đầy thì bỏ sự kiện cũ nhất.

**Trang mở cửa (`wifi`):** nhân viên vào `http://<địa chỉ bo>/` trong cùng Wi-Fi, nhập mã và mật khẩu. Bo xử lý như vân tay, khuôn mặt, chỉ thêm bước so mật khẩu:

| Trường hợp | `ketQua` | Bộ đếm sai |
|---|---|---|
| Thiết bị đang khóa | `tu_choi_dang_khoa` | Không |
| Mã không có trong `nhanVien` | `sai`, `maNV` rỗng | Có |
| Sai mật khẩu, hoặc chưa đặt mật khẩu | `sai` | Có |
| Đúng, chưa có giờ | `tu_choi_chua_co_gio` | Về 0 |
| Đúng, ngoài lịch | `tu_choi_ngoai_lich` | Về 0 |
| Đúng, trong lịch | `thanh_cong` với `gioCong`, mở cửa | Về 0 |

Sự kiện đi vào cùng hàng đợi, nên vẫn lên ThingsBoard đầy đủ; mất Internet thì gửi bù sau.

**Lượt quét khuôn mặt:** camera chỉ chấm công khi có người bắt đầu lượt quét (bấm `*` ở cửa), tối đa 10 giây, mỗi lượt sinh đúng một sự kiện:

- Khớp cùng một người ở 2 khung hình liên tiếp: chấm công cho người đó.
- Thấy mặt nhưng không khớp ai ở 5 khung hình, hoặc hết giờ mà chưa khớp: `sai`, tính vào bộ đếm sai.
- Không thấy khuôn mặt nào: `het_gio_cho`, không tính vào bộ đếm sai.

### Trạng thái

Gửi khi có thay đổi và mỗi 60 giây:

```json
{"cua": "dong", "khoaThietBi": false, "soLanSai": 0, "rssi": -58, "den": false, "pir": "ok", "cuaKetNoi": true}
```

| Khóa | Giá trị | Firmware 0.3.0 |
|---|---|---|
| `cua` | `mo` hoặc `dong` | Có |
| `khoaThietBi` | `true` khi thiết bị đang bị khóa vì sai 3 lần | Có |
| `soLanSai` | Số lần sai liên tiếp | Có |
| `rssi` | Sóng Wi-Fi, dBm | Có |
| `den` | `true` khi đèn đang bật | Đã gửi từ firmware 0.3.0 (gói riêng `{"den", "pir"}`, khi đổi, cách nhau ít nhất 2 giây, và mỗi 60 giây) |
| `pir` | `ok`, `ket` (giữ mức 1 quá `pirKetSau` giây) hoặc `lam_nong` (60 giây đầu sau khi bật) | Đã gửi từ firmware 0.3.0, cùng gói với `den` |
| `cuaKetNoi` | `false` khi bo khóa cửa (WROOM) không trả lời 3 nhịp tim liền | Đã gửi từ firmware 0.3.0 (gói riêng, khi đổi và mỗi 60 giây) |

## 3. Cấu hình (ThingsBoard gửi xuống, thuộc tính dùng chung)

Nội dung lấy bằng:

```json
{"sharedKeys": "nhanVien,lichVaoCua,gioLam,cauHinh,matKhau"}
```

**`nhanVien`**: danh sách mã và tên. Mã gồm chữ in hoa và số, tối đa 8 ký tự.

```json
{"NV01": "Nguyễn Văn An", "NV02": "Trần Thị Bình", "NV03": "Lê Văn Cường"}
```

**`lichVaoCua`**: ngày 1 là thứ Hai, ngày 7 là Chủ nhật. Người không có trong `rieng` dùng `macDinh`.

```json
{
  "phienBan": 3,
  "macDinh": [{"ngay": [1, 2, 3, 4, 5], "tu": "07:30", "den": "18:00"}],
  "rieng": {"NV03": [{"ngay": [6, 7], "tu": "08:00", "den": "12:00"}]}
}
```

Hai mốc biên đều được vào: 07:30 và 18:00 là trong lịch, 18:01 là ngoài lịch. `tu` phải nhỏ hơn `den`.

**`gioLam`**: giờ làm chuẩn. `treToiDa` là số phút cho phép trễ.

```json
{"vao": "08:00", "ra": "17:00", "treToiDa": 5, "rieng": {"NV02": {"vao": "09:00", "ra": "18:00", "treToiDa": 0}}}
```

**`cauHinh`**:

```json
{"tuKhoaSau": 5, "soLanSaiToiDa": 3, "nguongMat": 0.5, "denTatSau": 30, "pirKetSau": 120}
```

`tuKhoaSau` từ 1 đến 60 giây, `soLanSaiToiDa` từ 1 đến 10, `nguongMat` từ 0,3 đến 0,95. `denTatSau` (5 đến 3600 giây, mặc định 30) và `pirKetSau` (10 đến 3600 giây, mặc định 120) là tùy chọn; giá trị ngoài khoảng thì bo dùng mặc định.

**`matKhau`**: mật khẩu dạng chữ. Khóa là `ADMIN` hoặc mã có trong `nhanVien`, giá trị chỉ gồm chữ số, 6 đến 8 số.

```json
{"ADMIN": "246810", "NV01": "111222", "NV03": "135790"}
```

Không có `ADMIN` thì mật khẩu quản trị là `123456`. Nhân viên không có trong `matKhau` thì chưa mở được bằng trang Wi-Fi. Khi xóa nhân viên, bỏ mã đó khỏi `matKhau` trước rồi mới sửa `nhanVien`.

Dữ liệu sai định dạng thì thiết bị giữ cấu hình cũ và báo lỗi ở `loiCauHinh`. Thiết bị lưu bản đã nhận vào flash, nên mất Internet vẫn dùng được.

### Thuộc tính thiết bị báo lên

```json
{"phienBanFirmware": "0.3.0", "phienBanLich": 3, "loiCauHinh": ""}
```

Dashboard so `phienBanLich` với `lichVaoCua.phienBan` để hiện "đã đồng bộ". Từ phiên bản 2 không còn `muoi` và `thachThuc`.

Thiết bị gửi thêm `sinhTrac` khi khởi động, khi nối lại và mỗi khi danh sách đổi (đăng ký, xóa, thêm nhân viên):

```json
{"sinhTrac": {"NV1": {"mat": 0, "vanTay": false}, "NV5": {"mat": 5, "vanTay": 5}}}
```

`mat` là số mẫu khuôn mặt đã lưu; `vanTay` là số ô có mẫu, `false` khi chưa có, `null` khi không thấy cảm biến. Bảng nhân viên trên dashboard Quản trị hiện hai cột Khuôn mặt, Vân tay từ thuộc tính này.

## 4. Lệnh (RPC từ dashboard xuống)

Chỉ dashboard Quản trị gửi lệnh. Mọi lệnh là của quản trị viên, không cần mật khẩu. Sự kiện ghi `maNV: "ADMIN"` (riêng `xoaNhanVien` ghi mã bị xóa), `phuongThuc: "web"`, `gioCong: "khong_tinh"`.

```json
{"method": "moCua", "params": {}}
```

| Lệnh | Tham số | Việc thiết bị làm |
|---|---|---|
| `moCua` | `{}` hoặc `{"nguoi": "ADMIN"}` | Mở cửa, không xét lịch |
| `khoaCua` | `{}` | Đóng cửa ngay |
| `moKhoaThietBi` | `{}` | Mở khóa thiết bị, tắt còi, đặt bộ đếm sai về 0 |
| `dangKyKhuonMat` | `{"doiTuong": "NV03"}` | Vào chế độ đăng ký khuôn mặt |
| `dangKyVanTay` | `{"doiTuong": "NV03"}` | Vào chế độ đăng ký vân tay |
| `xoaNhanVien` | `{"doiTuong": "NV03"}` | Xóa khuôn mặt, vân tay và lượt chấm công trong ngày của mã đó. Mật khẩu xóa bằng cách bỏ mã khỏi `matKhau` |

Bỏ từ phiên bản 2: `datMatKhau` (trả `khong_ho_tro`, mật khẩu đặt bằng thuộc tính `matKhau`) và `moCua` của nhân viên (`nguoi` khác `ADMIN` thì trả `sai_tham_so`). Tham số không dùng tới thì thiết bị bỏ qua; `nguoi`, `doiTuong` có mặt thì phải là chuỗi.

Trả lời:

```json
{"ok": true}
```

```json
{"ok": false, "loi": "dang_khoa"}
```

| `loi` | Ý nghĩa |
|---|---|
| `dang_khoa` | Thiết bị đang bị khóa, chỉ nhận `moKhoaThietBi` |
| `khong_co_nhan_vien` | `doiTuong` không có trong `nhanVien` |
| `sai_tham_so` | Tham số không phải chuỗi, hoặc `moCua` có `nguoi` khác `ADMIN` |
| `khong_ho_tro` | Không có lệnh này |
| `dang_ban` | Đang đăng ký cho người khác |
| `cua_mat_ket_noi` | Không liên lạc được bo khóa cửa (WROOM), chỉ với `moCua`. Firmware 0.3.0 kiểm tra trước khi chạy lệnh |

Lệnh RPC không tính vào bộ đếm sai. Thứ tự kiểm tra: tên lệnh (`khong_ho_tro`), tham số (`sai_tham_so`), đang khóa (`dang_khoa`), rồi tới mã nhân viên.

- Dashboard chờ tối đa 5 giây, hết giờ thì báo "thiết bị không phản hồi". Không dùng RPC lưu lại (persistent), để lệnh cũ không chạy muộn.
- Firmware 0.3.0 chưa có cảm biến vân tay nên trả `khong_ho_tro` cho `dangKyVanTay`.
- `dangKyKhuonMat` và `dangKyVanTay` trả `{"ok": true}` ngay khi bắt đầu. Kết quả cuối gửi bằng sự kiện `dang_ky`: `thanh_cong`, `het_gio_cho` (quá 30 giây) hoặc `sai` (khuôn mặt trùng người khác, bị hủy, không lưu được).

## 5. Mật khẩu và trang trên bo

**Không có bảo mật, nhóm chủ động chọn như vậy** (chốt ngày 24/12/2026). Mật khẩu chỉ dùng để biết ai đang mở cửa.

- Đặt trên dashboard Quản trị, lưu dạng chữ trong thuộc tính `matKhau` (mục 3). Ai xem được thuộc tính trên ThingsBoard đều thấy mật khẩu.
- Bo so mật khẩu tại chỗ với bản đã đồng bộ trong flash. Lần đầu chạy firmware 0.3.0 trên bo từng chạy 0.2.0, bo xóa khóa cũ `muoi` và `k.<mã>`.
- Mật khẩu quản trị (`ADMIN`, mặc định `123456`) dùng cho bàn phím ở cửa và trang quản trị trên bo.
- Mật khẩu nhân viên dùng cho trang mở cửa trên bo.

Hai trang do bo phát ra bằng HTTP thường, chỉ mở được trong cùng mạng Wi-Fi với bo:

| Đường dẫn | Việc |
|---|---|
| `GET /` | Trang mở cửa cho nhân viên: ô mã nhân viên, ô mật khẩu, nút Mở cửa, dòng kết quả. Không cần đăng nhập |
| `POST /api/mo_cua` | Thân `{"nguoi": "NV03", "matKhau": "135790"}`. Trả `{"ok": true, "ten": "Lê Văn Cường", "gioCong": "di_muon"}` hoặc `{"ok": false, "loi": "..."}` với `loi` là `sai_mat_khau`, `khong_co_nhan_vien`, `ngoai_lich`, `dang_khoa`, `chua_co_gio` hoặc `mat_noi` (bo quá bận) |
| `GET /camera` (và `/quan-tri`) | Màn hình camera cho người dùng: chỉ xem hình, khuôn mặt đang thấy, lượt chấm công gần nhất, trạng thái cửa. Không đăng nhập, không có lệnh nào |

## 6. Cảnh báo

| Loại | Tạo khi | Mức | Xóa khi |
|---|---|---|---|
| Thiết bị bị khóa | `khoaThietBi` bằng `true` | Critical | `khoaThietBi` bằng `false` |
| Nhân viên đi muộn | `gioCong` bằng `di_muon` | Warning | Quản trị viên xóa vào cuối ngày |
| Mất kết nối khóa cửa | `cuaKetNoi` bằng `false` | Critical | `cuaKetNoi` bằng `true` |
| PIR kẹt | `pir` bằng `ket` | Warning | `pir` bằng `ok` |

Hai luật cuối chưa đặt trên ThingsBoard. Firmware đã gửi `cuaKetNoi` và `pir`.

Gói Free cho 200 cảnh báo mỗi tháng. Khi một cảnh báo chưa xóa, lượt đi muộn tiếp theo cập nhật chính cảnh báo đó thay vì tạo mới, nên mỗi ngày chỉ tốn khoảng một cảnh báo. Danh sách từng người đi muộn xem ở bảng sự kiện, không xem ở cảnh báo.

Hai luật đầu đặt ở tab Alarm rules của thiết bị `cua-cham-cong-1`. Đã thử ngày 16/12/2026 bằng thiết bị giả lập:

- Sai 3 lần: cảnh báo `Thiết bị bị khóa` hiện sau khoảng 3 giây. Quản trị viên mở khóa thì cảnh báo tự chuyển sang Cleared.
- Hai người đến muộn liên tiếp: chỉ có một cảnh báo `Nhân viên đi muộn`.
- Quản trị viên xóa cảnh báo đi muộn: không tự hiện lại dù thiết bị vẫn gửi trạng thái. Có lượt đi muộn mới thì tạo cảnh báo mới.

## 7. Phân quyền

| Tài khoản | Loại | Dashboard | Gửi lệnh |
|---|---|---|---|
| Quản trị viên | Tenant | Quản trị | Có, không cần mật khẩu |
| Quản lý | Customer | Chuyên cần | Không có nút lệnh |

Nhân viên không có tài khoản ThingsBoard; họ mở cửa và chấm công bằng trang Wi-Fi trên bo (mục 5). Theo tài liệu, tài khoản Customer mặc định có quyền gọi RPC, và chia sẻ dashboard ở mức chỉ đọc cũng kèm quyền này. Thiết bị không kiểm tra người gửi lệnh, nên tài khoản Quản lý về lý thuyết cũng gửi được lệnh; nhóm chấp nhận điều này (mục 5).

## 8. Giới hạn gói Free so với nhu cầu

| Hạng mục | Giới hạn | Dự kiến dùng |
|---|---|---|
| Thiết bị | 5 | 1 |
| Dashboard | 5 | 2 |
| Người dùng | 5 | 2 |
| Customer | 2 | 1 |
| Bản tin mỗi tháng | 500.000 | Khoảng 45.000 |
| Điểm dữ liệu mỗi tháng | 1.000.000 | Khoảng 180.000 |
| Cảnh báo mỗi tháng | 200 | Khoảng 30 |
| Lưu dữ liệu | 30 ngày | Xuất CSV mỗi tháng |
| Email, SMS | 0 | Không dùng |

Đã xem trên tài khoản ngày 16/12/2026:

- Hạn mức ở trang API usage khớp với bảng trên.
- Tạo widget riêng: được, đã nhập widget `Chấm công`. Vai trò riêng (Roles): có nút thêm, chưa tạo thử.
- Xuất CSV: widget chấm công có nút xuất riêng, ThingsBoard cũng có nút xuất dữ liệu trên widget.
- Kết nối MQTT có TLS bằng token của thiết bị và đọc bốn thuộc tính dùng chung: đạt, cấu hình về sau khoảng 0,35 giây.
- Đã đặt thuộc tính máy chủ `inactivityTimeout` = 120000 (ms) cho `cua-cham-cong-1`. Thiết bị tắt thì dashboard báo mất kết nối, đã thấy khi thử. Thiết bị phải giữ liên lạc (MQTT keepalive hoặc bản tin) với chu kỳ ngắn hơn 120 giây.

## 9. Nguồn

- Giới hạn gói: https://thingsboard.io/docs/paas/reference/subscriptions/ và https://thingsboard.io/pricing/
- MQTT: https://thingsboard.io/docs/paas/reference/mqtt-api/
- Phân quyền: https://thingsboard.io/docs/paas/user-guide/rbac/
- Lệnh RPC: https://thingsboard.io/docs/paas/user-guide/rpc/
- Luật cảnh báo: https://thingsboard.io/docs/paas/user-guide/alarm-rules/
- Nhật ký hệ thống: https://thingsboard.io/docs/paas/user-guide/security/audit-log/
