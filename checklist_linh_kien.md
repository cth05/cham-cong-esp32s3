# Checklist linh kiện thực tế

Cập nhật: 24/12/2026, sau khi thử từng bộ phận.

Trạng thái: **Đạt** = đã chạy thử trên bo · **Đã đổi** = khác đề cương nhưng dùng được · **Đã bỏ** = không dùng nữa · **Hỏi lại** = chưa rõ đã mua hoặc đã lắp chưa

## Hai bo điều khiển

| Bo | Chip | Cổng trên máy | Việc | Firmware thử |
|---|---|---|---|---|
| **ESP32-S3 N16R8** (bo chính) | ESP32-S3 v0.2, flash 16 MB, PSRAM 8 MB | COM7 (cổng USB có sẵn của chip); COM6 khi cắm cổng CH343 | Camera, vân tay, LCD, bàn phím, PIR, đèn, còi, nút xanh, kết nối ThingsBoard | `thu_bo_phan`, trang http://127.0.0.1:8771 |
| **ESP32 WROOM** (bo khóa cửa) | ESP32-D0WD-V3 v3.1, flash 8 MB, chip USB CH340 | COM9 | Chỉ quay servo cửa, nhận lệnh từ S3 qua LAN | `thu_servo_wroom`, trang http://127.0.0.1:8772 |

Firmware Wi-Fi + MQTT có sẵn trên bo WROOM trước khi nạp đã được sao lưu nguyên 8 MB ở thư mục `sao_luu/` (không đưa lên GitHub) (đã đối chiếu khớp). Một bo WROOM khác từng nạp firmware servo ngày 21/12 là một bo khác, hiện không dùng.

## Linh kiện

| # | Món theo đề cương | Món thực tế | Trạng thái | Nối vào | Ghi chú |
|---|---|---|---|---|---|
| 1 | Bo ESP32-S3 N16R8 | Bo "ESP32-S3 WROOM", hai cổng USB-C | Đạt | Cấp điện bằng cổng USB riêng | Tự kiểm tra đạt hết các mục, bài chạy lâu không lỗi |
| 2 | Camera OV5640 | Camera OV3660 | Đã đổi, Đạt | Cáp dẹt của bo | Mã 0x3660, khoảng 11 ảnh/giây ở 320x240, phát hiện được mặt người thật. Thỉnh thoảng báo `FB-OVF`, không ảnh hưởng |
| 3 | Cảm biến vân tay AS608 | AS608, mã module JM-101B, cáp 8 dây, shop Lập Trình Nhúng A-Z | Đạt, đã đăng ký được 1 mẫu | S3: dây cam vào GPIO 39, dây trắng vào GPIO 42, tím 3V3, xanh dương GND | 57600 bps, sức chứa 300 mẫu. Có một lần không trả lời ngay sau khi nạp firmware, thử lại thì được: cần theo dõi bằng bài 3 |
| 4 | LCD 1602 kèm mạch I2C | LCD 1602A nền xanh dương, mạch I2C PCF8574T hàn sẵn | Đạt ở 3,3 V | S3: SDA GPIO 41, SCL GPIO 40, VCC 3V3 | Địa chỉ 0x26. Chữ hơi mờ ở 3,3 V, chỉnh bằng núm xanh. Cấp 5 V thì phải có mạch chuyển mức (mục 19) |
| 5 | Bàn phím 4x4 | Bàn phím màng 4x3 (0–9, *, #), đầu cắm 7 lỗ | Đã đổi, Đạt | Qua PCF8574 HW-171, P0–P6 | Sơ đồ phím đã dò và lưu trong bo. Từng có lúc báo dây P3 chạm P4 hoặc P5, bài chạy lâu sau đó không thấy lại |
| 6 | Module PCF8574 | Module HW-171, chip PCF8574T | Đạt | S3: chung I2C với LCD, cấp 3,3 V | Địa chỉ 0x20. Không cắm LCD vào đầu J5 vì VCC và GND ngược nhau |
| 7 | Servo SG90 | Micro Servo 9g SG90 (180°), gắn cánh cửa bìa | Đã đổi chỗ, Đạt | **WROOM: GPIO 14**, đỏ vào 5 V adapter, nâu vào GND chung | Đã chuyển khỏi S3 sang bo WROOM. Góc đóng 0°, mở 90°. Dải xung 500–2400 µs. GPIO 14 của ESP32 tự phát xung ngắn lúc khởi động, nên servo có thể giật nhẹ khi cấp điện; nếu thấy giật thì đổi sang GPIO 13 hoặc 18 trên trang thử |
| 8 | Buzzer | Buzzer active khoảng 12 mm | Đạt | S3: GPIO 47 qua S8050, còi lấy 3V3 | Không cần điện trở nối tiếp |
| 9 | PIR HC-SR501 | Mạch HC-SR501, hai núm chỉnh, jumper vàng | Đạt sau khi chỉnh | S3: OUT vào GPIO 14, VCC 5 V adapter | Jumper **H**, núm thời gian hết ngược chiều kim đồng hồ, độ nhạy vừa đủ khoảng 1,5–2 m. Cách ăng-ten S3 ít nhất 10–15 cm, đèn không chiếu vào PIR. Chờ khoảng 1 phút sau khi cấp điện |
| 10 | Cảm biến ánh sáng | Không dùng | Đã bỏ | – | Có người là bật đèn, không xét trời sáng hay tối |
| 11 | Đèn LED trắng 5 V | Tấm LED trắng 5 V 1 W, mã G163 | Đạt | S3: GPIO 2 qua S8050, nguồn 5 V adapter | Dòng khoảng 200 mA. Chân B dùng 2 điện trở 1 kΩ song song |
| 12 | LED đỏ, LED xanh | Module LED RGB KY-016 | Đã bỏ | – | Báo bằng LCD và còi. GPIO 1 và 3 để trống |
| 13 | Nút nhấn (2 cái) | 2 nút tròn gắn vỏ hộp, đỏ và xanh lá | Đổi: chỉ dùng nút xanh | S3: nút xanh vào GPIO 21 và GND | Nút xanh chỉ để **tắt còi báo động**, không mở cửa, không mở khóa thiết bị. Nút đỏ (từng nối P7 của HW-171) đã bỏ |
| 14 | Transistor NPN, điện trở 1 kΩ | S8050 và điện trở 1 kΩ 1/4 W | Đạt | 2 con: còi và đèn | S8050 là NPN, S8550 là PNP, không dùng thay nhau |
| 15 | Điện trở 10 kΩ, 220 Ω | Không cần | Đã bỏ | – | Nút xanh dùng điện trở kéo lên trong chip |
| 16 | Breadboard | Không dùng | Đã bỏ | – | Hàn trên PCB đục lỗ |
| 17 | Dây cắm | Dây đực-cái 20 cm | Hỏi lại | – | |
| 18 | Nguồn 5 V cho servo | Adapter 5 V rời | Đạt | Servo (có tụ 470 µF), đèn, PIR | Hai bo cấp điện bằng cổng USB riêng. GND của adapter nối chung với GND của từng bo có linh kiện dùng nguồn 5 V. Không nối chân 5V của bo vào adapter |
| 19 | (thêm) | Mạch chuyển mức I2C 3,3 V – 5 V | Hỏi lại | – | Chỉ cần nếu muốn cấp 5 V cho LCD để chữ đậm hơn |
| 20 | (thêm) | PCB đục lỗ hai mặt 9 x 15 cm | Hỏi lại | – | |
| 21 | (thêm) | Header cái 20 chân, 2 thanh | Hỏi lại | – | Đế cắm bo ESP32-S3 |
| 22 | (thêm) | Tụ hóa 470 µF, từ 10 V trở lên | Hỏi lại | Song song nguồn servo, sát servo | |
| 23 | (thêm) | Mỏ hàn, thiếc | Hỏi lại | – | |
| 24 | (thêm) | Header 1x40, dây 24–26 AWG | Hỏi lại | – | |
| 25 | (thêm) | Module USB-C cái ra chân | Có thể bỏ | – | Không cần nữa nếu dùng adapter 5 V rời |
| 26 | (thêm) | Bo ESP32 WROOM, cáp USB dữ liệu | Đạt | Xem mục "Hai bo điều khiển" | Bo khóa cửa |

## Chân đã dùng

**ESP32-S3**

| GPIO | Linh kiện |
|---|---|
| 41 / 40 | I2C SDA / SCL: LCD 0x26, PCF8574 0x20 |
| 2 | Đèn trắng (S8050) |
| 47 | Còi (S8050) |
| 14 | PIR OUT |
| 39 / 42 | Vân tay: RX của bo (dây cam) / TX của bo (dây trắng) |
| 21 | Nút xanh |
| 0 | BOOT: bật/tắt đèn bằng tay |
| 4–13, 15–18 | Camera |
| 1, 3, 38, 48 | Để trống |

**ESP32 WROOM**

| GPIO | Linh kiện |
|---|---|
| 14 | Servo SG90 (dây cam) |
| Còn lại | Để trống |

## Chân của bo S3 (đọc từ chữ in trên bo và sơ đồ của shop)

| Nhóm | GPIO |
|---|---|
| Camera chiếm, không dùng được | 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 17, 18 |
| PSRAM chiếm, không dùng được (dấu * trên bo) | 35, 36, 37 |
| Cổng nạp code (TX, RX) | 43, 44 |
| Trống, dùng tốt | 1, 2, 14, 21, 41, 42, 47 |
| Trống nếu không dùng thẻ nhớ (dấu S trên bo) | 38, 39, 40 |
| Dùng được nhưng có lưu ý | 3 (chọn chế độ JTAG lúc khởi động), 48 (đèn RGB trên bo), 19 và 20 (cổng USB còn lại) |
| Tránh dùng | 0 (nút BOOT), 45, 46 (chọn chế độ khởi động) |

GPIO 2 có nối sẵn một đèn LED nhỏ trên bo (chữ "IO2").

## Cảm biến vân tay JM-101B: cách nối dây

Hình chú thích: [so_do/jm101b_thu_tu_day.png](so_do/jm101b_thu_tu_day.png)

Đếm từ phía có chữ J4. Thứ tự chân lấy từ tài liệu JM-101 v1.8, trang 7. Màu dây của cáp này **không** theo quy ước thường gặp: dây đỏ không phải nguồn, dây đen không phải GND.

| Chân | Màu dây | Chức năng | Nối vào bo |
|---|---|---|---|
| 1 | Tím | 3,3 V | 3V3 |
| 2 | Cam | TX | Chân RX của ESP32-S3 (chốt sau) |
| 3 | Trắng | RX | Chân TX của ESP32-S3 (chốt sau) |
| 4 | Xanh dương | GND | GND |
| 5 | Xanh lá | Chạm (Touch) | Không bắt buộc |
| 6 | Vàng | Nguồn 3,3 V cho phần chạm | Không bắt buộc |
| 7 | Đen | USB D+ | Không dùng |
| 8 | Đỏ | USB D- | Không dùng |

Mạch thực tế là phiên bản khác một chút so với hình trong tài liệu, nên cần kiểm tra lại lần cuối trước khi cấp nguồn.

Thông số theo tài liệu: nguồn 3,0 đến 3,6 V, dòng làm việc tối đa 60 mA, UART 57600 bps, 8 bit dữ liệu, 2 bit dừng, lưu tối đa 150 vân tay. Shop ghi dòng 100 đến 150 mA và lưu 120 vân tay; khi thiết kế lấy theo số của shop cho an toàn.

## LCD 1602A: cách nối

Chân của mạch I2C: GND, VCC, SDA, SCL. Trên mạch có hai điện trở 4,7 kΩ (R8, R9), theo thiết kế thường gặp là kéo SDA và SCL lên VCC. Vì vậy khi cấp 5 V, hai dây này có thể lên 5 V, quá mức 3,3 V của ESP32-S3.

| Cách nối | Dùng khi nào |
|---|---|
| VCC vào 3V3, SDA và SCL nối thẳng | Chỉ để thử địa chỉ. An toàn cho bo nhưng chữ có thể rất mờ |
| VCC vào 5 V, SDA và SCL đi qua mạch chuyển mức | Dùng chính thức |

Chỉnh độ đậm của chữ bằng núm xoay màu xanh. Miếng cắm hai chân cạnh chữ LED dùng để bật đèn nền, giữ nguyên.

## Việc phải sửa theo đồ thật

| Món | Code | Báo cáo |
|---|---|---|
| Camera OV3660 | Đã sửa trong firmware | Chưa sửa: đổi OV5640 thành OV3660 trong phần chữ, bảng linh kiện, Phụ lục 2 và các hình |
| Vân tay JM-101B | UART 57600 bps, TX cảm biến vào GPIO 39, RX cảm biến vào GPIO 42, chứa 300 mẫu | Chưa sửa: giữ tên AS608, ghi thêm "module JM-101B" |
| LCD 1602A | Địa chỉ I2C 0x26. SDA 41, SCL 40 | Thêm mạch chuyển mức I2C vào bảng linh kiện và Phụ lục 2 |
| Bàn phím 4x3 | Quét 4 hàng x 3 cột qua PCF8574, còn dư 1 chân | Đổi 4x4 thành 4x3 trong phần chữ, bảng linh kiện, Phụ lục 2 và các hình |
| PCF8574 | Địa chỉ I2C 0x20, cấp 3,3 V | Không phải sửa |
| Servo SG90 | Chuyển sang bo ESP32 WROOM (GPIO 14), nhận lệnh mở cửa từ S3 qua UDP trong LAN (lệnh chữ thường, không bảo mật) | Thêm bo WROOM vào bảng linh kiện, sơ đồ khối và Phụ lục 2; sửa luồng mở cửa |
| Buzzer | Loại tự kêu: bật tắt GPIO 47 qua S8050, còi lấy nguồn 3V3 | Thêm một transistor và một điện trở 1 kΩ cho buzzer |
| PIR HC-SR501 | Bỏ qua 1 phút đầu; có người thì bật đèn và bật sẵn camera; báo kẹt khi OUT giữ mức 1 quá lâu | Sửa thuật toán đèn: thêm bật camera và phát hiện PIR kẹt |
| Bỏ cảm biến ánh sáng | Đèn chỉ phụ thuộc PIR, bớt một chân GPIO | Sửa 29 đoạn: mục tiêu, tác nhân, chức năng 10, bảng linh kiện, luồng dữ liệu, thuật toán đèn, kế hoạch, KT-18, KT-19, Phụ lục 2; sửa hình ngữ cảnh và hình chi tiết |
| Bỏ LED RGB | Báo đúng, sai, khóa bằng LCD và còi | Bỏ LED đỏ, LED xanh khỏi bảng linh kiện, luồng dữ liệu và Phụ lục 2; sửa chỗ "LED đỏ nhấp nháy" khi khóa |
| Nút nhấn | Chỉ một nút xanh, để tắt còi báo động. Bật điện trở kéo lên trong chip | Bỏ nút đỏ và điện trở 10 kΩ, 220 Ω khỏi bảng linh kiện và Phụ lục 2 |
| Bỏ breadboard | Không ảnh hưởng | Đổi breadboard thành PCB đục lỗ trong bảng linh kiện và Phụ lục 2 |
| Nguồn | Không ảnh hưởng | Ghi nguồn là adapter 5 V rời cho servo, đèn, PIR; hai bo cấp qua USB |
