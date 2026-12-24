"""Cài Wi-Fi cho cả hai bo qua cáp USB, chờ hai bo vào mạng rồi in địa chỉ IP.

Chạy:  python noi_wifi.py [--s3 COM7] [--cua COM9]
- Bo ESP32-S3 phải chạy firmware cham_cong, bo ESP32 WROOM phải chạy firmware khoa_cua.
- Tên và mật khẩu Wi-Fi lấy từ config.json (wifi_ssid, wifi_password) nếu có, không thì hỏi trên màn hình.
  Mật khẩu không in ra màn hình và không ghi vào file nào.
- Laptop phải vào cùng Wi-Fi đó thì mới thử được hai bo từ laptop.
Kết quả ghi vào mang_noi_bo.json (chỉ có địa chỉ, không có mật khẩu).
"""
import argparse
import getpass
import json
import socket
import time
import urllib.request
from pathlib import Path

import serial
from serial.tools import list_ports

GOC = Path(__file__).resolve().parents[1]
CAU_HINH = GOC / "config.json"
KET_QUA = GOC / "mang_noi_bo.json"
CONG_UDP = 4210


def tim_cong(chi_dinh, la_s3):
    if chi_dinh:
        return chi_dinh
    for p in list_ports.comports():
        if la_s3 and p.vid == 0x303A:  # cổng USB có sẵn của ESP32-S3
            return p.device
        if not la_s3 and (p.vid, p.pid) in ((0x1A86, 0x7523), (0x10C4, 0xEA60)):  # CH340, CP2102 trên bo WROOM
            return p.device
    return None


class Bo:
    """Gửi một dòng lệnh, chờ dòng "KQ {...}". Tự mở lại cổng khi bo khởi động lại."""

    def __init__(self, ten, cong):
        self.ten, self.cong, self.s = ten, cong, None

    def _mo(self):
        if self.s:
            return
        s = serial.Serial()
        s.port, s.baudrate, s.timeout, s.write_timeout = self.cong, 115200, 0.3, 2
        s.dtr = s.rts = False  # hai chân này nối với nút RST và BOOT, để False thì mở cổng không làm bo khởi động lại
        s.open()
        self.s = s

    def _dong(self):
        if self.s:
            try:
                self.s.close()
            except (serial.SerialException, OSError):
                pass
        self.s = None

    def hoi(self, dong, cho=5.0):
        het = time.time() + cho
        while time.time() < het:
            try:
                self._mo()
                self.s.reset_input_buffer()
                self.s.write(dong.encode() + b"\n")
                han = time.time() + 2
                while time.time() < han:
                    d = self.s.readline().decode(errors="replace")
                    i = d.find("KQ {")
                    if i >= 0:
                        return json.loads(d[i + 3:])
            except (serial.SerialException, OSError, json.JSONDecodeError):
                self._dong()  # cổng biến mất lúc bo khởi động lại
                time.sleep(1)
        return None

    def cho_ip(self, cho=45):
        het = time.time() + cho
        t = None
        while time.time() < het:
            t = self.hoi("tt", 3)
            if t and t.get("ip"):
                return t
            time.sleep(2)
        return t


def lay_wifi():
    ch = json.loads(CAU_HINH.read_text(encoding="utf-8-sig")) if CAU_HINH.exists() else {}
    if ch.get("wifi_ssid"):
        print(f"Dùng Wi-Fi trong config.json: {ch['wifi_ssid']}")
        return ch["wifi_ssid"], ch.get("wifi_password", ""), ch.get("accesstoken", "").strip()
    ssid = input("Tên Wi-Fi (phải là mạng 2,4 GHz): ").strip()
    mk = getpass.getpass("Mật khẩu Wi-Fi (gõ không hiện): ")
    return ssid, mk, ch.get("accesstoken", "").strip()


def thu_udp(ip):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(1.5)
    try:
        for _ in range(3):
            s.sendto(b"TT", (ip, CONG_UDP))
            try:
                return s.recvfrom(64)[0].decode(errors="replace")
            except socket.timeout:
                continue
    except OSError:
        pass
    finally:
        s.close()
    return None


def thu_http(ip):
    try:
        with urllib.request.urlopen(f"http://{ip}/", timeout=4) as r:
            return r.status == 200
    except OSError:
        return False


def main():
    ds = argparse.ArgumentParser(description="Cài Wi-Fi cho bo ESP32-S3 và bo khóa cửa WROOM, rồi in địa chỉ IP")
    ds.add_argument("--s3", help="cổng của bo ESP32-S3, ví dụ COM7")
    ds.add_argument("--cua", help="cổng của bo khóa cửa WROOM, ví dụ COM9")
    ds.add_argument("--chi-xem", action="store_true", help="không cài lại Wi-Fi, chỉ hỏi địa chỉ")
    a = ds.parse_args()

    c_s3, c_cua = tim_cong(a.s3, True), tim_cong(a.cua, False)
    print(f"Bo ESP32-S3:    {c_s3 or 'KHÔNG THẤY'}")
    print(f"Bo khóa cửa:    {c_cua or 'KHÔNG THẤY'}")
    if not c_s3 and not c_cua:
        raise SystemExit("Không thấy bo nào. Kiểm tra cáp USB (phải là cáp có truyền dữ liệu).")
    s3 = Bo("ESP32-S3", c_s3) if c_s3 else None
    cua = Bo("khóa cửa", c_cua) if c_cua else None

    if s3 and not s3.hoi("tt"):
        print("Bo ESP32-S3 không trả lời: đã nạp firmware cham_cong chưa? Bỏ qua bo này.")
        s3 = None
    if cua:
        t = cua.hoi("tt")
        if not t or t.get("loai") != "khoa_cua":
            print("Bo khóa cửa không trả lời: đã nạp firmware khoa_cua chưa? Bỏ qua bo này.")
            cua = None
    if not s3 and not cua:
        raise SystemExit(1)

    if not a.chi_xem:
        ssid, mk, token = lay_wifi()
        if not ssid or len(ssid.encode()) > 32 or (mk and not 8 <= len(mk.encode()) <= 63):
            raise SystemExit("Tên Wi-Fi phải từ 1 đến 32 ký tự, mật khẩu để trống hoặc từ 8 đến 63 ký tự.")
        if cua:
            kq = cua.hoi(json.dumps({"wifi": {"ssid": ssid, "matKhau": mk}}))
            print("Khóa cửa: đã cài Wi-Fi." if kq and kq.get("ok") else f"Khóa cửa: KHÔNG cài được ({kq})")
        if s3:
            if not token:
                print("ESP32-S3: config.json không có accesstoken, không cài được Wi-Fi cho bo này.")
                s3 = None
            else:
                kq = s3.hoi(json.dumps({"caiDat": {"ssid": ssid, "matKhauWifi": mk, "token": token}}))
                print("ESP32-S3: đã cài Wi-Fi, bo đang khởi động lại." if kq and kq.get("ok") else f"ESP32-S3: KHÔNG cài được ({kq})")
                s3._dong()
                time.sleep(4)

    print("Đang chờ hai bo vào mạng (tối đa 45 giây)...")
    t_s3 = s3.cho_ip() if s3 else None
    t_cua = cua.cho_ip() if cua else None

    ket_qua = {}
    print("\n================ ĐỊA CHỈ TRONG MẠNG ================")
    if s3:
        if t_s3 and t_s3.get("ip"):
            ip = t_s3["ip"]
            ket_qua["s3"] = {"ip": ip}
            print(f"ESP32-S3 (chấm công)   IP {ip}   sóng {t_s3.get('rssi')} dBm")
            print(f"  Trang mở cửa nhân viên:   http://{ip}/")
            print(f"  Màn hình camera:          http://{ip}/camera")
            print(f"  ThingsBoard:              {'đã kết nối' if t_s3.get('mqtt') else 'chưa kết nối (đợi thêm chút, hoặc mạng không ra được Internet)'}")
        else:
            print("ESP32-S3: CHƯA vào được Wi-Fi. Xem lại tên, mật khẩu, mạng có phải 2,4 GHz không.")
    if cua:
        if t_cua and t_cua.get("ip"):
            ip = t_cua["ip"]
            ket_qua["khoa_cua"] = {"ip": ip, "ten": t_cua.get("ten"), "cong_udp": t_cua.get("congUdp", CONG_UDP)}
            print(f"Khóa cửa (WROOM)       IP {ip}   tên {t_cua.get('ten')}   UDP {t_cua.get('congUdp')}   sóng {t_cua.get('rssi')} dBm")
            print(f"  Servo GPIO {t_cua.get('chan')}, đóng {t_cua.get('gocDong')}°, mở {t_cua.get('gocMo')}°, cửa đang {t_cua.get('cua')}")
        else:
            loi = t_cua.get("loiWifi") if t_cua else None
            if t_cua and not t_cua.get("daCaiWifi"):
                print("Khóa cửa: chưa cài Wi-Fi. Chạy lại không có --chi-xem để cài.")
            else:
                print(f"Khóa cửa: CHƯA vào được Wi-Fi{f' (mã lỗi {loi})' if loi else ''}. Xem lại tên, mật khẩu, mạng 2,4 GHz.")

    ip_s3, ip_cua = ket_qua.get("s3", {}).get("ip"), ket_qua.get("khoa_cua", {}).get("ip")
    if ip_s3 and ip_cua and ip_s3.rsplit(".", 1)[0] != ip_cua.rsplit(".", 1)[0]:
        print("\nCẢNH BÁO: hai bo nằm ở hai dải địa chỉ khác nhau, có thể đang vào hai mạng khác nhau.")

    if ip_s3 and ip_cua:
        kq = s3.hoi(json.dumps({"caiDat": {"cua": ip_cua}}))
        print(f"\nĐã báo địa chỉ bo khóa cửa cho ESP32-S3." if kq and kq.get("ok") else f"\nKhông báo được địa chỉ khóa cửa cho ESP32-S3 ({kq})")
        t = None
        for _ in range(6):  # bo S3 hỏi bo khóa cửa mỗi 3 giây
            time.sleep(2)
            t = s3.hoi("tt", 3)
            if t and t.get("cua", {}).get("ketNoi"):
                break
        c = (t or {}).get("cua", {})
        print(f"ESP32-S3 nói chuyện với khóa cửa: {'ĐƯỢC, cửa đang ' + c.get('trangThai', '?') if c.get('ketNoi') else 'CHƯA được'}")

    print("\n================ THỬ TỪ LAPTOP ================")
    if ip_cua:
        tl = thu_udp(ip_cua)
        print(f"Khóa cửa: {'trả lời ' + repr(tl) if tl else 'KHÔNG trả lời'}")
    if ip_s3:
        print(f"Trang trên ESP32-S3: {'mở được' if thu_http(ip_s3) else 'KHÔNG mở được'}")
    if (ip_cua and not tl) or (ip_s3 and not thu_http(ip_s3)):
        print("Laptop không tới được bo: kiểm tra laptop đã vào cùng Wi-Fi chưa. Nếu đã vào mà vẫn không được,"
              " mạng đang chặn các thiết bị nói chuyện với nhau (AP isolation), hãy dùng mạng khác hoặc tắt tính năng này.")

    if ket_qua:
        KET_QUA.write_text(json.dumps(ket_qua, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"\nĐã ghi địa chỉ vào {KET_QUA}")


if __name__ == "__main__":
    main()
