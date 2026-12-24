"""Cài đặt bo chấm công và gõ lệnh thử qua cáp USB.

Chạy:  python bang_lenh.py [--port COM7]
Lần đầu chương trình tự cài Wi-Fi và token vào bo.
Mật khẩu quản trị và nhân viên không đặt ở đây: sửa thuộc tính dùng chung matKhau trên dashboard Quản trị.
Wi-Fi và token lấy từ config.json (wifi_ssid, wifi_password, accesstoken); thiếu Wi-Fi thì hỏi trên màn hình.
"""
import argparse
import getpass
import json
import queue
import re
import threading
import time
from datetime import datetime
from pathlib import Path

import serial
from serial.tools import list_ports

CAU_HINH = Path(__file__).resolve().parents[2] / "config.json"
HANG_USB = (0x1A86, 0x303A, 0x10C4)  # CH343, Espressif, CP210x
NHAT_KY = re.compile(r"[IWE] \(\d+\) (?:cham_cong|mang|kho): ([^\x1b]*)")  # bỏ các dòng của ESP-IDF
HUONG_DAN = """Lệnh:
  tt           xem trạng thái bo
  vt NV01      giả lập chấm công bằng vân tay
  mat NV02     giả lập chấm công bằng khuôn mặt
  quet         quét khuôn mặt bằng camera để chấm công, như bấm * ở cửa
  sai          giả lập người lạ thử vân tay
  bp           nhập mật khẩu quản trị như trên bàn phím
  wifi NV01    như nhân viên mở cửa bằng trang Wi-Fi trên bo (hỏi mật khẩu)
  cai          cài lại Wi-Fi và token
  thoat"""


class Bo:
    def __init__(self, cong):
        self.cong, self.s, self.tra_loi = cong, None, queue.Queue()
        self._mo()
        threading.Thread(target=self._doc, daemon=True).start()

    def _mo(self):
        s = serial.Serial()
        s.port = self.cong or next((p.device for p in list_ports.comports() if p.vid in HANG_USB), None)
        if not s.port:
            raise serial.SerialException("không thấy bo, hãy kiểm tra dây USB")
        s.baudrate, s.timeout, s.write_timeout = 115200, 0.5, 3
        s.dtr = s.rts = False  # hai chân này điều khiển nút RST và BOOT của bo
        s.open()
        self.s = s

    def _doc(self):
        while True:
            try:
                d = self.s.readline().decode(errors="replace").rstrip()
            except (serial.SerialException, OSError, TypeError):
                # Cổng OTG biến mất một lúc khi bo khởi động lại
                self.s.close()
                time.sleep(1)
                try:
                    self._mo()
                except (serial.SerialException, OSError):
                    pass
                continue
            vi_tri = d.find("KQ {")
            if vi_tri >= 0:
                self.tra_loi.put(json.loads(d[vi_tri + 3:]))
            elif (m := NHAT_KY.search(d)):
                print(m[1])
            elif any(x in d for x in ("Guru Meditation", "Backtrace", "abort()", "ESP_ERROR_CHECK")):
                print("BO GẶP LỖI:", d)

    def gui(self, dong, cho_tra_loi=False):
        while not self.tra_loi.empty():
            self.tra_loi.get()
        self.s.write(dong.encode() + b"\n")
        if cho_tra_loi:
            return self.tra_loi.get(timeout=5)

    def trang_thai(self):
        for _ in range(4):
            try:
                return self.gui("tt", True)
            except (queue.Empty, serial.SerialException, OSError):
                time.sleep(1)
        raise SystemExit("Bo không trả lời. Đã nạp firmware cham_cong chưa?")


def cai_mang(bo):
    ch = json.loads(CAU_HINH.read_text(encoding="utf-8-sig"))
    if ch.get("wifi_ssid"):
        ssid, mk = ch["wifi_ssid"], ch.get("wifi_password", "")
    else:
        ssid = input("Tên Wi-Fi (mạng 2,4 GHz): ").strip()
        mk = getpass.getpass("Mật khẩu Wi-Fi (gõ không hiện): ")
    if len(ssid.encode()) > 32 or (mk and not 8 <= len(mk.encode()) <= 64):
        print("Tên Wi-Fi dài quá 32 ký tự hoặc mật khẩu không nằm trong khoảng 8 đến 64 ký tự.")
        return
    kq = bo.gui(json.dumps({"caiDat": {"ssid": ssid, "matKhauWifi": mk, "token": ch["accesstoken"].strip()}}), True)
    print("Đã cài Wi-Fi và token, bo đang khởi động lại." if kq["ok"] else f"Không cài được: {kq['loi']}")
    time.sleep(3)


def in_trang_thai(t):
    gio = datetime.fromtimestamp(t["gio"] / 1000).strftime("%d/%m/%Y %H:%M:%S") if t["gio"] else "chưa có"
    print(f"Wi-Fi:         {t['ip'] + ' (' + str(t['rssi']) + ' dBm)' if t['ip'] else 'chưa kết nối'}\n"
          f"Camera:        {'sẵn sàng, xem tại http://' + t['ip'] + '/' if t['camera'] and t['ip'] else 'sẵn sàng' if t['camera'] else 'không thấy camera'}\n"
          f"ThingsBoard:   {'đã kết nối' if t['mqtt'] else 'chưa kết nối'}\n"
          f"Giờ trên bo:   {gio}\n"
          f"Nhân viên:     {t['nhanVien']}\n"
          f"Chờ gửi:       {t['hangDoi']} sự kiện\n"
          f"Cửa:           {'mở' if t['cuaMo'] else 'đóng'}{', thiết bị đang bị khóa' if t['khoa'] else ''}")


def main():
    ds = argparse.ArgumentParser(description="Cài đặt bo chấm công và gõ lệnh thử")
    ds.add_argument("--port", help="ví dụ COM7; bỏ trống để tự tìm")
    try:
        bo = Bo(ds.parse_args().port)
    except (serial.SerialException, OSError) as loi:
        raise SystemExit(f"Không mở được cổng USB: {loi}")
    t = bo.trang_thai()
    if not t["coMatKhauAdmin"]:
        print("Bo chưa nhận thuộc tính matKhau, mật khẩu quản trị đang là mặc định 123456.")
    if not t["daCaiMang"]:
        cai_mang(bo)
    in_trang_thai(bo.trang_thai())
    print(HUONG_DAN)
    while True:
        try:
            lenh, _, doi_so = input().strip().partition(" ")
        except (EOFError, KeyboardInterrupt):
            return
        try:
            if lenh == "thoat":
                return
            elif lenh == "tt":
                in_trang_thai(bo.trang_thai())
            elif lenh == "cai":
                cai_mang(bo)
            elif lenh == "wifi":
                print(bo.gui(f"wifi {doi_so.strip().upper()} {getpass.getpass('Mật khẩu: ')}", True))
            elif lenh == "bp":
                bo.gui("bp " + getpass.getpass("Mật khẩu: "))
            elif lenh in ("vt", "mat", "sai", "quet"):
                bo.gui(f"{lenh} {doi_so.strip().upper()}".strip())
            elif lenh:
                print(HUONG_DAN)
        except (queue.Empty, serial.SerialException, OSError):
            print("Bo chưa trả lời, hãy thử lại.")


if __name__ == "__main__":
    main()
