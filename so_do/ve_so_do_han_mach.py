# Vẽ sơ đồ hàn mạch dạng nhãn nối (net label): các đầu cùng tên, cùng màu thì hàn nối với nhau.
import html
OUT = r"C:/Users/admin/Desktop/IOT/so_do/so_do_han_mach.html"

NET = {  # tên nhãn: (màu nền, màu chữ)
    "5V-BO": ("#e8590c", "#fff"), "5V-NGOAI": ("#c92a2a", "#fff"), "3V3": ("#7048e8", "#fff"),
    "GND": ("#212529", "#fff"), "NC": ("#ffffff", "#868e96"),
}
def mau(net):
    if net in NET: return NET[net]
    return ("#d0ebff", "#1864ab")  # tín hiệu

W = 1500
svg = []
def t(x, y, s, size=14, w="normal", anchor="start", fill="#212529"):
    svg.append(f'<text x="{x}" y="{y}" font-size="{size}" font-weight="{w}" text-anchor="{anchor}" fill="{fill}">{html.escape(s)}</text>')
def nhan(x, y, net, phai=True):
    bg, fg = mau(net)
    w = 9 * len("để trống" if net == "NC" else net) + 18
    x0 = x if phai else x - w
    stroke = "#adb5bd" if net == "NC" else bg
    pts = (f"{x0},{y-11} {x0+w-8},{y-11} {x0+w},{y} {x0+w-8},{y+11} {x0},{y+11}" if phai else
           f"{x0+8},{y-11} {x0+w},{y-11} {x0+w},{y+11} {x0+8},{y+11} {x0},{y}")
    svg.append(f'<polygon points="{pts}" fill="{bg}" stroke="{stroke}"/>')
    t(x0 + w / 2 + (-3 if phai else 3), y + 5, "để trống" if net == "NC" else net, 12, "bold", "middle", fg)

def khoi(x, y, w, ten, phu, chan, ben="phai", nen="#f8f9fa"):
    """chan: list (tên chân, nhãn). Nhãn vẽ ra phía 'ben'."""
    h = 46 + 28 * len(chan)
    svg.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" fill="{nen}" stroke="#495057" stroke-width="1.5"/>')
    t(x + w / 2, y + 20, ten, 15, "bold", "middle")
    if phu: t(x + w / 2, y + 36, phu, 11, "normal", "middle", "#495057")
    for i, (c, net) in enumerate(chan):
        yy = y + 58 + 28 * i
        if ben == "phai":
            t(x + w - 10, yy + 5, c, 13, "normal", "end")
            svg.append(f'<line x1="{x+w}" y1="{yy}" x2="{x+w+14}" y2="{yy}" stroke="#495057" stroke-width="1.5"/>')
            nhan(x + w + 14, yy, net, True)
        else:
            t(x + 10, yy + 5, c, 13)
            svg.append(f'<line x1="{x-14}" y1="{yy}" x2="{x}" y2="{yy}" stroke="#495057" stroke-width="1.5"/>')
            nhan(x - 14, yy, net, False)
    return y + h

# ---- Bo ESP32-S3 ở giữa ----
trai = [("5V", "NC"), ("3V3", "3V3"), ("GND", "GND"), ("GPIO 14", "PIR"), ("GPIO 38", "SERVO"),
        ("GPIO 39", "VT-TX"), ("GPIO 42", "VT-RX")]
phai = [("GPIO 41", "SDA"), ("GPIO 40", "SCL"), ("GPIO 2", "DEN"), ("GPIO 47", "COI"),
        ("GPIO 21", "NUT-XANH"), ("GPIO 1", "LED-XANH"), ("GPIO 3", "LED-DO")]
bx, by, bw = 620, 120, 260
bh = 70 + 30 * 7
svg.append(f'<rect x="{bx}" y="{by}" width="{bw}" height="{bh}" rx="10" fill="#e7f5ff" stroke="#1971c2" stroke-width="2.5"/>')
t(bx + bw / 2, by + 26, "ESP32-S3 N16R8", 17, "bold", "middle", "#1864ab")
t(bx + bw / 2, by + 44, "cắm USB: máy tính hoặc sạc ≥ 1 A", 11, "normal", "middle", "#1864ab")
for i, (c, net) in enumerate(trai):
    yy = by + 72 + 30 * i
    t(bx + 10, yy + 5, c, 13, "bold")
    svg.append(f'<line x1="{bx-14}" y1="{yy}" x2="{bx}" y2="{yy}" stroke="#1971c2" stroke-width="2"/>')
    nhan(bx - 14, yy, net, False)
for i, (c, net) in enumerate(phai):
    yy = by + 72 + 30 * i
    t(bx + bw - 10, yy + 5, c, 13, "bold", "end")
    svg.append(f'<line x1="{bx+bw}" y1="{yy}" x2="{bx+bw+14}" y2="{yy}" stroke="#1971c2" stroke-width="2"/>')
    nhan(bx + bw + 14, yy, net, True)
t(bx + bw / 2, by + bh + 20, "Thứ tự chân ở đây không theo vị trí thật:", 11, "normal", "middle", "#495057")
t(bx + bw / 2, by + bh + 35, "hàn theo số in trên bo.", 11, "normal", "middle", "#495057")

# ---- Nguồn USB-C riêng ----
y = khoi(80, 120, 230, "Adapter 5 V rời", "5 V một chiều, từ 2 A", [("Dây + (5V)", "5V-NGOAI"), ("Dây − (GND)", "GND")])
svg.append(f'<rect x="60" y="{y+16}" width="330" height="74" rx="8" fill="#fff5f5" stroke="#c92a2a" stroke-dasharray="5 4"/>')
t(75, y + 40, "Nối GND bo với GND adapter.", 13, "bold", fill="#c92a2a")
t(75, y + 60, "KHÔNG nối 5V-BO với 5V-NGOAI.", 13, "bold", fill="#c92a2a")
t(75, y + 79, "Hai đường 5 V phải tách riêng.", 12, fill="#c92a2a")

# ---- Cột trái: linh kiện ----
y0 = 350
y = khoi(80, y0, 230, "PIR HC-SR501", "đọc tên chân dưới chụp trắng", [("VCC", "5V-NGOAI"), ("OUT (giữa)", "PIR"), ("GND", "GND")])
y = khoi(80, y + 24, 230, "Servo SG90", "tụ 470 µF sát servo", [("Đỏ", "5V-NGOAI"), ("Cam", "SERVO"), ("Nâu", "GND")])
y = khoi(80, y + 24, 230, "Tụ 470 µF ≥ 10 V", "cắm ngược có thể nổ", [("Chân dài (+)", "5V-NGOAI"), ("Vạch trắng (−)", "GND")])
yv = khoi(80, y + 24, 230, "Vân tay AS608 (JM-101B)", "CHỈ 3,3 V · chưa thử", [("1 Tím", "3V3"), ("2 Cam (TX)", "VT-TX"), ("3 Trắng (RX)", "VT-RX"), ("4 Xanh dương", "GND"), ("5–8 lá, vàng, đen, đỏ", "NC")])

# ---- Cột phải ----
rx = 1190
y = khoi(rx, 120, 230, "LCD 1602 + mạch I2C", "địa chỉ 0x26 · đã thử", [("GND", "GND"), ("VCC", "3V3"), ("SDA", "SDA"), ("SCL", "SCL")], ben="trai")
y = khoi(rx, y + 24, 230, "PCF8574 HW-171", "địa chỉ 0x20 · đã thử", [("VCC", "3V3"), ("GND", "GND"), ("SDA", "SDA"), ("SCL", "SCL"), ("P0…P6", "PHIM 1-7"), ("P7", "NUT-DO")], ben="trai")
y = khoi(rx, y + 24, 230, "Bàn phím 4x3", "cắm thẳng vào P0…P6", [("7 dây", "PHIM 1-7")], ben="trai")
y = khoi(rx, y + 24, 230, "LED RGB KY-016", "có sẵn điện trở · chưa thử", [("R", "LED-DO"), ("G", "LED-XANH"), ("B", "NC"), ("−", "GND")], ben="trai")
y = khoi(rx, y + 24, 230, "Nút xanh lá (mở/đóng)", "chưa thử", [("Dây 1", "NUT-XANH"), ("Dây 2", "GND")], ben="trai")
yr = khoi(rx, y + 24, 230, "Nút đỏ (tắt còi)", "qua P7 của HW-171 · chưa thử", [("Dây 1", "NUT-DO"), ("Dây 2", "GND")], ben="trai")

# ---- Mạch transistor còi và đèn (vẽ chi tiết) ----
def mach_transistor(x, y, tieu_de, nguon, tai, rb, tin_hieu, ghi_chu):
    svg.append(f'<rect x="{x}" y="{y}" width="400" height="300" rx="10" fill="#fff" stroke="#495057" stroke-width="1.5"/>')
    t(x + 200, y + 24, tieu_de, 15, "bold", "middle")
    L = lambda x1, y1, x2, y2: svg.append(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="#212529" stroke-width="2"/>')
    cx = x + 250  # cột chính: nguồn - tải - C
    nhan(cx - 34, y + 50, nguon, True)
    L(cx, y + 61, cx, y + 80)
    svg.append(f'<rect x="{cx-30}" y="{y+80}" width="60" height="44" rx="5" fill="#fff9db" stroke="#212529" stroke-width="1.5"/>')
    t(cx, y + 107, tai, 13, "bold", "middle")
    t(cx + 36, y + 92, "(+)", 12); t(cx + 36, y + 122, "(−)", 12)
    L(cx, y + 124, cx, y + 160)
    # transistor S8050: thân tròn, B trái, C trên, E dưới
    svg.append(f'<circle cx="{cx-8}" cy="{y+180}" r="26" fill="#fff" stroke="#212529" stroke-width="1.5"/>')
    L(cx - 18, y + 166, cx - 18, y + 194)          # thanh B
    L(cx - 18, y + 173, cx, y + 160)               # C
    L(cx - 18, y + 187, cx, y + 200)               # E
    svg.append(f'<polygon points="{cx},{y+200} {cx-10},{y+199} {cx-4},{y+191}" fill="#212529"/>')
    t(cx + 6, y + 164, "C", 12, "bold"); t(cx + 6, y + 206, "E", 12, "bold")
    t(cx + 24, y + 185, "S8050", 12, "bold")
    L(cx, y + 200, cx, y + 250)
    nhan(cx - 25, y + 262, "GND", True)
    L(cx, y + 250, cx, y + 251)
    # chân B: điện trở nối tiếp tới GPIO
    by_ = y + 180
    L(cx - 50, by_, cx - 18, by_)
    t(cx - 40, by_ - 8, "B", 12, "bold")
    svg.append(f'<rect x="{cx-120}" y="{by_-9}" width="70" height="18" fill="#fff" stroke="#212529" stroke-width="1.5"/>')
    t(cx - 85, by_ - 14, rb, 12, "bold", "middle")
    L(cx - 160, by_, cx - 120, by_)
    nhan(cx - 160, by_, tin_hieu, False)
    # 10k từ B xuống GND (E)
    L(cx - 35, by_, cx - 35, by_ + 20)
    svg.append(f'<rect x="{cx-44}" y="{by_+20}" width="18" height="40" fill="#fff" stroke="#212529" stroke-width="1.5"/>')
    t(cx - 50, by_ + 45, "10 kΩ", 12, "bold", "end")
    L(cx - 35, by_ + 60, cx - 35, y + 250); L(cx - 35, y + 250, cx, y + 250)
    for i, g in enumerate(ghi_chu):
        t(x + 16, y + 52 + 18 * i, g, 12, fill="#495057")

ty = max(yv, yr, by + bh + 60) + 40
mach_transistor(300, ty, "Còi (đã thử: kêu to ở 3,3 V)", "3V3", "Còi", "1 kΩ", "COI", ["Còi tự kêu (active)", "Không cần điện trở", "nối tiếp còi"])
mach_transistor(800, ty, "Đèn trắng 5 V 1 W (đã thử)", "5V-NGOAI", "Đèn", "2 × 1 kΩ", "DEN", ["Hai điện trở 1 kΩ", "mắc song song", "(= 500 Ω)"])
t(750, ty + 330, "S8050: nhìn mặt có chữ, chân chĩa xuống, thường là E – B – C từ trái sang. Đối chiếu ảnh shop trước khi hàn. 10 kΩ không bắt buộc, giúp còi và đèn không kích lúc khởi động.", 12, "normal", "middle", "#495057")

H = ty + 350
svg_text = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="100%" font-family="Segoe UI, Arial, sans-serif">' + "".join(svg) + "</svg>"

bang = [
 ("PIR HC-SR501", "VCC → 5V adapter · OUT → GPIO 14 · GND → GND", "Bài thử sẵn sàng"),
 ("Servo SG90 (180°)", "Đỏ → 5V adapter · Cam → GPIO 38 · Nâu → GND chung · tụ 470 µF sát servo", "Đang tự quay: kiểm tra GND chung"),
 ("LCD 1602 + I2C", "VCC → 3V3 · GND → GND · SDA → GPIO 41 · SCL → GPIO 40", "Đã thử, chữ hơi mờ ở 3,3 V"),
 ("PCF8574 HW-171", "VCC → 3V3 · GND → GND · SDA → GPIO 41 · SCL → GPIO 40 · không dùng đầu J5", "Đã thử"),
 ("Bàn phím 4x3", "7 dây → P0…P6 của HW-171, P7 để cho nút đỏ", "Đã thử"),
 ("Còi (active)", "(+) → 3V3 · (−) → C của S8050 · B ← 1 kΩ ← GPIO 47 · E → GND", "Đã thử"),
 ("Đèn trắng 5 V 1 W", "(+) → 5V adapter · (−) → C của S8050 · B ← 2×1 kΩ song song ← GPIO 2 · E → GND", "Đã thử"),
 ("Vân tay AS608", "Tím → 3V3 · Cam → GPIO 39 · Trắng → GPIO 42 · Xanh dương → GND · 4 dây còn lại để trống", "Chưa thử"),
 ("LED RGB KY-016", "R → GPIO 3 · G → GPIO 1 · B để trống · − → GND", "Chưa thử"),
 ("Nút xanh lá", "Một dây → GPIO 21, dây kia → GND", "Chưa thử"),
 ("Nút đỏ", "Một dây → P7 của HW-171, dây kia → GND", "Chưa thử"),
]
rows = "".join(f"<tr><td><b>{html.escape(a)}</b></td><td>{html.escape(b)}</td><td>{html.escape(c)}</td></tr>" for a, b, c in bang)

doc = f"""<!DOCTYPE html>
<html lang="vi"><head><meta charset="utf-8"><title>Sơ đồ hàn mạch chấm công ESP32-S3</title>
<style>
body{{font-family:"Segoe UI",Arial,sans-serif;margin:24px auto;max-width:1500px;color:#212529;padding:0 16px}}
h1{{font-size:24px;margin:0 0 4px}} h2{{font-size:18px;margin:28px 0 8px}}
.phu{{color:#495057;margin:0 0 12px}}
table{{border-collapse:collapse;width:100%;font-size:14px}} td,th{{border:1px solid #ced4da;padding:6px 8px;text-align:left;vertical-align:top}}
th{{background:#f1f3f5}} .canh{{background:#fff5f5;border:1px solid #ffa8a8;border-radius:8px;padding:10px 14px;margin:12px 0}}
ol li{{margin:4px 0}}
@media print{{body{{margin:0;max-width:none}} h2{{break-after:avoid}} svg{{break-inside:avoid}}}}
</style></head><body>
<h1>Sơ đồ hàn mạch: hệ thống chấm công ESP32-S3</h1>
<p class="phu">Cập nhật 19/12/2026 (nguồn ngoài là adapter 5 V rời), theo các lần chạy thử trên bo. Cách đọc: <b>các đầu mang cùng tên nhãn thì hàn nối với nhau</b>. Màu nhãn: đỏ = 5V adapter rời, tím = 3V3, đen = GND, xanh nhạt = tín hiệu.</p>
<div class="canh"><b>Ba điều không được sai:</b> (1) AS608, PCF8574 và LCD chỉ nối <b>3V3</b>, không chạm 5V. (2) <b>GND của bo nối chung GND adapter 5 V</b>, nhưng hai đường 5V <b>không nối với nhau</b>. (3) Bo chỉ nhận điện qua cổng USB của nó, không đưa thêm 5V ngoài vào chân 5V.</div>
{svg_text}
<h2>Bảng nối từng linh kiện</h2>
<table><tr><th>Linh kiện</th><th>Nối</th><th>Tình trạng</th></tr>{rows}</table>
<h2>Nguồn</h2>
<table><tr><th>Nguồn</th><th>Nuôi</th><th>Dòng đỉnh ước tính</th></tr>
<tr><td>Cổng USB của bo → chân 3V3</td><td>ESP32 + camera, AS608, LCD, PCF8574, còi, LED RGB</td><td>khoảng 0,8 A</td></tr>
<tr><td>Cổng USB của bo → chân 5V</td><td>Chưa dùng (để dành cho LCD nếu sau này lắp mạch chuyển mức)</td><td></td></tr>
<tr><td>Adapter 5 V rời</td><td>Servo, đèn trắng, PIR</td><td>khoảng 0,9 A: chọn adapter từ 2 A</td></tr></table>
<p>Adapter phải là <b>5 V một chiều, có ổn áp</b> (đo không tải khoảng 5,0–5,3 V). Không dùng adapter 6 V, 9 V hay 12 V. Đo cực + và − bằng đồng hồ trước khi nối.</p>
<h2>Thứ tự hàn và thử</h2>
<ol>
<li>Hàn header cái cho bo ESP32 và dây nguồn: 3V3, GND; dây adapter 5 V và đường GND chung. Đo bằng đồng hồ: 3V3 và 5V adapter <b>không chập</b> xuống GND trước khi cắm bo.</li>
<li>LCD và HW-171 (I2C 41, 40).</li>
<li>Hai mạch transistor còi và đèn.</li>
<li>PIR và servo (tụ 470 µF).</li>
<li>Vân tay, LED RGB, hai nút nhấn: chưa có bài thử, sẽ viết sau.</li>
</ol>
<p class="phu">Còn trống: GPIO 48 (nối sẵn đèn RGB trên bo). Không dùng: GPIO 0, 45, 46 (chọn chế độ khởi động), 4–13, 15–18 (camera), 35–37 (PSRAM), 43, 44 (cổng nạp), 19, 20 (USB).</p>
</body></html>"""
open(OUT, "w", encoding="utf-8").write(doc)
print("ok", H)
