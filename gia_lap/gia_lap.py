"""Thiết bị chấm công giả lập, nối thật với ThingsBoard để thử dashboard khi chưa có firmware.

Chạy:  python gia_lap.py [--du-lieu-mau 7]
Tắt chương trình này trước khi chạy bo ESP32 thật, vì cả hai dùng chung một token.
"""
import argparse
import getpass
import json
import queue
import random
import socket
import ssl
import struct
import threading
import time
from collections import deque
from datetime import datetime, timedelta
from pathlib import Path

from thiet_bi import MUI_GIO, ThietBi

MAY_CHU = "mqtt.thingsboard.cloud"
GOC = Path(__file__).resolve().parent
CHU_DE = "v1/devices/me/"
HUONG_DAN = """Lệnh:
  vt NV01      chấm công bằng vân tay
  mat NV02     chấm công bằng khuôn mặt
  sai          người lạ thử vân tay
  bp           nhập mật khẩu quản trị trên bàn phím
  wifi NV01    nhân viên mở cửa bằng trang Wi-Fi trên bo (hỏi mật khẩu)
  thoat"""


class Mqtt:
    """MQTT 3.1.1 qua TLS, vừa đủ cho ThingsBoard: CONNECT, SUBSCRIBE, PUBLISH QoS 0 và 1, PING."""

    def __init__(self, token):
        s = ssl.create_default_context().wrap_socket(socket.create_connection((MAY_CHU, 8883), 15), server_hostname=MAY_CHU)
        self.sock, self.khoa_gui, self.ma = s, threading.Lock(), 0
        self.doc = s.makefile("rb")
        self._gui(0x10, self._chuoi("MQTT") + bytes([4, 0x82]) + struct.pack(">H", 60) + self._chuoi("gia-lap") + self._chuoi(token))
        ma = self.nhan()[1][1]
        if ma:
            raise PermissionError(f"ThingsBoard từ chối kết nối (mã {ma}). Kiểm tra token trong config.json")
        s.settimeout(90)

    @staticmethod
    def _chuoi(x):
        b = x.encode()
        return struct.pack(">H", len(b)) + b

    def _gui(self, dau, than):
        n, do_dai = len(than), b""
        while True:
            n, d = divmod(n, 128)
            do_dai += bytes([d | (128 if n else 0)])
            if not n:
                break
        with self.khoa_gui:
            self.sock.sendall(bytes([dau]) + do_dai + than)

    def _ma_moi(self):
        self.ma = self.ma % 65535 + 1
        return struct.pack(">H", self.ma)

    def dang_ky(self, chu_de):
        self._gui(0x82, self._ma_moi() + self._chuoi(chu_de) + b"\x01")

    def phat(self, chu_de, noi_dung):
        ma = self._ma_moi()
        self._gui(0x32, self._chuoi(chu_de) + ma + json.dumps(noi_dung, ensure_ascii=False).encode())
        return ma

    def ping(self):
        self._gui(0xC0, b"")

    def nhan(self):
        dau = self.doc.read(1)
        if not dau:
            raise ConnectionError("Mất kết nối")
        n, he = 0, 1
        while True:
            b = self.doc.read(1)[0]
            n += (b & 127) * he
            he *= 128
            if b < 128:
                break
        return dau[0], self.doc.read(n)

    def tin(self):
        """Trả về (chủ đề, nội dung) cho mỗi bản tin, hoặc (None, mã) khi một bản tin đã gửi được xác nhận."""
        while True:
            dau, than = self.nhan()
            if dau >> 4 == 4:
                yield None, than[:2]
            if dau >> 4 != 3:
                continue
            n = struct.unpack(">H", than[:2])[0]
            chu_de, vi_tri = than[2:2 + n].decode(), 2 + n
            if dau & 6:
                self._gui(0x40, than[vi_tri:vi_tri + 2])
                vi_tri += 2
            yield chu_de, json.loads(than[vi_tri:])


def tao_du_lieu_mau(tb, so_ngay):
    """Sinh lượt chấm công cho các ngày đã qua để bảng chuyên cần có dữ liệu."""
    rd = random.Random(1)
    hom_nay = datetime.now(MUI_GIO).replace(hour=0, minute=0, second=0, microsecond=0)
    for i in range(so_ngay, 0, -1):
        ngay = hom_nay - timedelta(days=i)
        luot = []
        for ma in tb.nhan_vien:
            vao = ngay + timedelta(minutes=8 * 60 + rd.choice([-12, -5, 2, 4, 9, 18]), seconds=rd.randrange(60))
            ra = ngay + timedelta(minutes=17 * 60 + rd.choice([-25, 1, 6, 15]), seconds=rd.randrange(60))
            luot += [(vao, ma), (ra, ma)]
        for luc, ma in sorted(luot):
            tb.cham_cong(ma, rd.choice(["van_tay", "khuon_mat"]), ts=int(luc.timestamp() * 1000))


def main():
    doi_so = argparse.ArgumentParser(description="Thiết bị chấm công giả lập")
    doi_so.add_argument("--du-lieu-mau", type=int, default=0, metavar="SO_NGAY", help="gửi dữ liệu mẫu cho số ngày đã qua")
    a = doi_so.parse_args()
    token = json.loads((GOC.parent / "config.json").read_text(encoding="utf-8"))["accesstoken"].strip()

    ket_noi = [None]
    # Sự kiện chỉ rời hàng đợi khi có xác nhận, gửi từng cái một: gửi dồn sẽ vượt giới hạn gói Free và bị ngắt kết nối.
    hang_doi, dang_gui = deque(maxlen=200), None

    def gui(loai, nd):
        if loai == "su_kien":
            hang_doi.append({"ts": nd[0], "values": nd[1]})
        elif ket_noi[0]:
            ket_noi[0].phat(CHU_DE + ("telemetry" if loai == "trang_thai" else "attributes"), nd)

    tb = ThietBi(gui, GOC / "trang_thai.json")

    viec = queue.Queue()

    def doc_mang():
        while True:
            try:
                m = Mqtt(token)
                for x in ("attributes", "attributes/response/+", "rpc/request/+"):
                    m.dang_ky(CHU_DE + x)
                viec.put(("noi", m))
                for tin in m.tin():
                    viec.put(("tin", (m, *tin)))
            except PermissionError as loi:
                viec.put(("dung", str(loi)))
                return
            except (OSError, ValueError) as loi:
                viec.put(("mat", str(loi)))
                time.sleep(5)

    def doc_ban_phim():
        while True:
            try:
                viec.put(("go", input()))
            except EOFError:
                return

    for f in (doc_mang, doc_ban_phim):
        threading.Thread(target=f, daemon=True).start()
    can_du_lieu, nhip = a.du_lieu_mau, time.time()
    while True:
        try:
            loai, nd = viec.get(timeout=0.3)
        except queue.Empty:
            loai, nd = None, None
        try:
            if loai == "noi":
                ket_noi[0], dang_gui = nd, None
                print(f"Đã kết nối {MAY_CHU}\n{HUONG_DAN}")
                nd.phat(CHU_DE + "attributes/request/1", {"sharedKeys": "nhanVien,lichVaoCua,gioLam,cauHinh,matKhau"})
                tb.bao_trang_thai()
            elif loai == "mat":
                ket_noi[0] = None
                print("Mất kết nối, thử lại sau 5 giây:", nd)
            elif loai == "dung":
                print(nd)
                return
            elif loai == "tin":
                m, chu_de, du_lieu = nd
                if chu_de is None:
                    if du_lieu == dang_gui:
                        hang_doi.popleft()
                        dang_gui = None
                elif chu_de.startswith(CHU_DE + "rpc/request/"):
                    tra_loi = tb.xu_ly_lenh(du_lieu.get("method"), du_lieu.get("params"))
                    m.phat(CHU_DE + "rpc/response/" + chu_de.rsplit("/", 1)[1], tra_loi)
                    print("Lệnh", du_lieu.get("method"), "->", tra_loi)
                else:
                    tb.nhan_cau_hinh(du_lieu.get("shared", du_lieu))
                    print("Đã nhận cấu hình", ", ".join(du_lieu.get("shared", du_lieu)))
                    if can_du_lieu and tb.nhan_vien:
                        tao_du_lieu_mau(tb, can_du_lieu)
                        can_du_lieu = 0
            elif loai == "go":
                lenh, _, ma = nd.strip().partition(" ")
                if lenh in ("vt", "mat"):
                    tb.cham_cong(ma.strip().upper(), "van_tay" if lenh == "vt" else "khuon_mat")
                elif lenh == "sai":
                    tb.cham_cong("", "van_tay")
                elif lenh == "bp":
                    tb.ban_phim(getpass.getpass("Mật khẩu: "))
                elif lenh == "wifi":
                    print(tb.mo_cua_wifi(ma.strip().upper(), getpass.getpass("Mật khẩu: ")))
                elif lenh == "thoat":
                    return
                elif lenh:
                    print(HUONG_DAN)
            tb.chay()
            if ket_noi[0] and hang_doi and dang_gui is None:
                dang_gui = ket_noi[0].phat(CHU_DE + "telemetry", hang_doi[0])
            if ket_noi[0] and time.time() - nhip > 50:
                nhip = time.time()
                ket_noi[0].ping()
                tb.bao_trang_thai()
        except OSError as loi:
            ket_noi[0] = None
            print("Không gửi được:", loi)


if __name__ == "__main__":
    main()
