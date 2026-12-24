# Firmware chấm công 0.3.0

Bo tự vào Wi-Fi, lấy giờ, kết nối ThingsBoard qua MQTT có TLS, nhận diện khuôn mặt ngay trên bo và làm đúng `api/thingsboard_api.md`.

## Cài lần đầu

1. Tắt trình giả lập (`gia_lap`), vì nó dùng chung token với bo.
2. Cắm bo vào máy tính, cổng USB nào cũng được.
3. Nạp, chạy trong thư mục `firmware` (đổi COM7 thành cổng của bạn): `.\idf.ps1 cham_cong -p COM7 flash`
4. Chạy `cham_cong\bang_lenh.bat`. Chương trình cài Wi-Fi và token (hỏi Wi-Fi nếu `config.json` chưa có `wifi_ssid` và `wifi_password`).
5. Trên dashboard Quản trị, đặt mật khẩu quản trị và mật khẩu nhân viên. Chúng nằm trong thuộc tính dùng chung `matKhau`.

Sau đó bo chạy độc lập, chỉ cần cấp điện.

## Hai trang trên bo, mở trong cùng Wi-Fi

Gõ `tt` trong `bang_lenh.bat` để xem địa chỉ, ví dụ `http://172.20.10.2/`. Địa chỉ có thể đổi khi bo vào lại mạng.

| Địa chỉ | Ai dùng | Việc |
|---|---|---|
| `http://<địa chỉ bo>/` | Nhân viên, bằng điện thoại | Nhập mã nhân viên và mật khẩu để mở cửa. Được tính là chấm công (`phuongThuc: "wifi"`), xét lịch và giờ công như vân tay, khuôn mặt. Sai 3 lần liên tiếp thì thiết bị bị khóa |
| `http://<địa chỉ bo>/camera` | Người dùng tại cửa | Màn hình chỉ xem: hình camera có khung mặt, khuôn mặt đang thấy, lượt chấm công gần nhất, trạng thái cửa và thiết bị, hướng dẫn chấm công. Không đăng nhập, không có nút sửa hay xóa; tối đa 2 người xem hình cùng lúc. `/quan-tri` mở cùng trang này |

Sự kiện vẫn gửi lên ThingsBoard như mọi cách chấm công khác; mất Internet thì vào hàng đợi và gửi bù sau.

Hai trang dùng HTTP thường, mật khẩu gửi thẳng dạng chữ, nên chỉ dùng trong mạng của nhóm. Tắt trang quản trị bằng `CONFIG_CHAM_CONG_TRANG_CAMERA`; trang mở cửa luôn bật.

## Mật khẩu (bản không bảo mật)

Từ 0.3.0 nhóm đã chốt bỏ toàn bộ phần HMAC và PBKDF2:

- Mật khẩu đặt trên ThingsBoard bằng thuộc tính dùng chung `matKhau`, ví dụ `{"ADMIN": "246810", "NV01": "111222"}`. Khóa là `ADMIN` hoặc mã có trong `nhanVien`; giá trị chỉ gồm chữ số, 6 đến 8 số. Sai thì bo giữ bản cũ và báo `loiCauHinh`.
- Bo lưu bản đồng bộ trong flash (`ch.matKhau`) và so mật khẩu ngay trên bo, nên mất Internet vẫn dùng được.
- Không có `ADMIN` thì mật khẩu quản trị là `123456` (bàn phím và trang quản trị).
- Lần đầu chạy 0.3.0 trên bo từng chạy 0.2.0: bo xóa các khóa cũ `muoi` và `k.<mã>`.
- Lệnh RPC từ dashboard Quản trị không cần mật khẩu. Nhân viên không mở cửa qua ThingsBoard nữa.

## Các file

| File | Việc |
|---|---|
| `main/thiet_bi.cpp` | Logic chấm công, lịch, khóa, kiểm tra lệnh. Không đụng tới mạng hay phần cứng |
| `main/mang.cpp` | Wi-Fi, giờ, MQTT |
| `main/hang_doi.cpp` | Giữ tối đa 200 sự kiện chưa gửi, còn nguyên khi mất điện |
| `main/camera.cpp` | Camera, nhận diện, đăng ký khuôn mặt, lượt quét |
| `main/web.cpp`, `main/mo_cua.html`, `main/trang.html` | Trang mở cửa cho nhân viên và trang quản trị (camera) chạy trên bo |
| `main/tai_cho.cpp` | LCD, bàn phím, nút xanh, còi, đèn, PIR, vân tay (xem mục dưới) |
| `main/van_tay.hpp` | Lệnh cho cảm biến vân tay AS608, chép từ `thu_bo_phan` |
| `main/bang_o.cpp` | Bảng ô vân tay: mã nhân viên ↔ ô trong cảm biến |
| `main/bo_dau.cpp` | Bỏ dấu tiếng Việt cho LCD |
| `main/kho.cpp` | Đọc ghi vùng nhớ `du_lieu` |
| `main/main.cpp` | Nối các phần trên lại, nhận lệnh từ cáp USB |
| `bang_lenh.py` | Công cụ trên máy tính |

Logic trong `thiet_bi.cpp` có bản Python giống hệt ở `gia_lap/thiet_bi.py`. Sửa một bên thì sửa cả bên kia.

## Linh kiện tại cửa (`tai_cho.cpp`)

Hai task riêng: `tai_cho` (I2C cổng 0 cho LCD và bàn phím, các chân GPIO, mỗi 10 ms) và `van_tay` (UART1, mỗi 250 ms). Hai task chỉ báo việc về task chính bằng `nho_lam`; chỉ task chính gọi `ThietBi`. LCD và còi suy ra từ sự kiện `ThietBi` gửi.

- **LCD 1602** (0x26, SDA 41 / SCL 40): chỉ ghi khi chữ đổi. Màn hình chờ `San sang` / `20:08 T5 24/12`; có người thì `Bam * quet mat` / `hoac dat van tay`, dòng 2 xen kẽ địa chỉ trang nhân viên `IP 192.168.1.131` mỗi 2 giây; dòng 2 thay phiên các lỗi nền (`Mat ket noi cua`, `PIR loi`, `Van tay loi`, `Mat mang`). Vào Wi-Fi thì hiện IP 5 giây; giữ `#` 3 giây để xem lại. Tên nhân viên bỏ dấu. Rút LCD hay bàn phím ra cắm lại thì tự dò lại sau 3 giây.
- **Bàn phím 4x3** (PCF8574 0x20): sơ đồ phím đọc từ phân vùng `nvs`, namespace `thu_phim` (dò một lần bằng firmware thử bàn phím, không có trong repo). Số hiện `******`, tối đa 8; `*` khi chưa nhập là quét mặt, khi đang nhập là xóa một số; `#` gửi mật khẩu quản trị; `#` khi chưa nhập và cửa đang mở thì gửi `DONG` cho bo khóa cửa (trạng thái `cua` trên ThingsBoard về `dong` khi hết `tuKhoaSau`); 10 giây không bấm thì bỏ. Bíp mỗi phím.
- **Còi** (GPIO 47): sai 3 tiếng ngắn, đúng 1 ngắn, ngoài lịch hoặc chưa có giờ 1 dài, cửa không trả lời 2 ngắn. Khóa thiết bị: kêu liên tục tới khi bấm nút xanh hoặc sau 60 giây. Khởi động lại khi đang khóa thì LCD vẫn báo khóa nhưng còi không kêu.
- **Nút xanh** (GPIO 21): chỉ tắt còi.
- **Nút BOOT trên bo** (GPIO 0): bật/tắt đèn bằng tay. Đèn đang sáng thì tắt (PIR không bật lại cho tới khi người đó đi khỏi), đèn đang tắt thì bật. Hết người `denTatSau` giây thì tự về chế độ tự động theo PIR. LCD báo "Den: TAT" / "Den: BAT" 2 giây. Giữ BOOT lúc cắm điện hoặc bấm RST thì bo vào chế độ nạp firmware như mọi bo ESP32.
- **PIR** (GPIO 14) **và đèn** (GPIO 2): 60 giây đầu `pir: "lam_nong"`. PIR lên 1, bấm phím, đặt ngón tay thì bật đèn; đang nhập phím, đang quét mặt, đang đăng ký thì giữ đèn; tắt sau `denTatSau` giây (mặc định 30). PIR giữ 1 quá `pirKetSau` giây (mặc định 120) thì `pir: "ket"` và bỏ qua PIR tới khi về 0. Gửi `{"den", "pir"}` lên ThingsBoard khi đổi (cách nhau ít nhất 2 giây) và mỗi 60 giây.
- **Vân tay** (AS608, UART1, RX GPIO 39 / TX GPIO 42, tự dò tốc độ và dây đảo): đặt ngón tay → khớp ô → mã nhân viên → chấm công `van_tay`; không khớp hoặc ô không thuộc ai là `sai`. Phải nhấc tay ra mới quét tiếp. Bảng ô: `NV07` → ô 7; mã khác lấy ô trống nhỏ nhất, lưu ở mục `vt.<mã>`. `dangKyVanTay`: `Dat ngon tay` → `Nhac tay ra` → `Dat lai ngon do`, hết 30 giây là `het_gio_cho`; một ngón đã có ở ô khác thì xóa ô cũ rồi lưu vào ô của người đang đăng ký. Đăng ký xong thì phải nhấc tay và chờ 3 giây mới chấm công lại. `xoaNhanVien` xóa cả mẫu vân tay. Không thấy cảm biến thì dò lại mỗi 10 giây, đăng ký vân tay trả `khong_ho_tro`.
- **Camera** vẫn luôn bật như trước; chưa làm bật tắt camera theo PIR (`camTatSau`).

`tt` có thêm mục `taiCho` (lcd, banPhim, soDoPhim, vanTay, soMau, sucChua, pir, pirMuc, den, denMuc, baoDong, coiLan, phimLan, nutXanhLan, nganXep, lcdChu) và `soLanSai`.

Lệnh thử thêm (khi bật `CONFIG_CHAM_CONG_LENH_THU`): `phim 123456#` như bấm từng phím; `mokhoa` như lệnh `moKhoaThietBi`; `rpc {...}` như một lệnh RPC từ dashboard.

## Chưa có

- Bật tắt camera theo PIR (`camTatSau`): camera luôn bật.
- Chưa thử với ngón tay thật: chấm công và đăng ký vân tay (cảm biến không trả lời lúc thử ngày 24/12/2026).
- Lệnh giả lập cho phép ai cắm được cáp USB mở cửa. Trước khi dùng thật phải tắt `CONFIG_CHAM_CONG_LENH_THU`.
- Token, mật khẩu Wi-Fi và mật khẩu trong flash không được mã hóa.

## Bo khóa cửa (ESP32 WROOM)

Cửa thật nằm ở bo WROOM chạy `firmware/khoa_cua`; `main/cua.cpp` gửi lệnh UDP (`MO 7`, `DONG`, `TT`) tới cổng 4210 và hỏi `TT` mỗi 3 giây.

- Địa chỉ: `firmware/noi_wifi.bat` tự báo cho bo S3 (`{"caiDat":{"cua":"192.168.1.136"}}` qua cáp USB). Chưa có địa chỉ thì bo tự phát `TT` cho cả mạng để dò.
- Bo khóa cửa tự đóng sau `tuKhoaSau` + 2 giây, kể cả khi lệnh `DONG` bị mất.
- Mất 3 nhịp liền: gửi `cuaKetNoi: false` lên ThingsBoard, lệnh `moCua` từ dashboard trả `cua_mat_ket_noi`.
- `tt` trong `bang_lenh.bat` có thêm mục `cua` (địa chỉ, kết nối, trạng thái).
