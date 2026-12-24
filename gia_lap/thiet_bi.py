"""Logic của thiết bị chấm công theo api/thingsboard_api.md, không phụ thuộc mạng hay phần cứng."""
import json
import re
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

MUI_GIO = timezone(timedelta(hours=7))
MAT_KHAU_MAC_DINH = "123456"  # mật khẩu quản trị khi chưa đặt
LENH_QUAN_TRI = ("khoaCua", "moKhoaThietBi", "dangKyKhuonMat", "dangKyVanTay", "xoaNhanVien")
CHAM_CONG = ("van_tay", "khuon_mat")


def mat_khau_hop_le(mk):
    """Chỉ chữ số, từ 6 đến 8 số (bàn phím nhận tối đa 8 số)."""
    return isinstance(mk, str) and re.fullmatch("[0-9]{6,8}", mk) is not None


def phut(hhmm):
    gio, p = hhmm.split(":")
    gio, p = int(gio), int(p)
    if not (0 <= gio < 24 and 0 <= p < 60):
        raise ValueError(hhmm)
    return gio * 60 + p


class ThietBi:
    """gui(loai, noi_dung): loai là 'su_kien' (ts, values), 'trang_thai' (values) hoặc 'thuoc_tinh' (values)."""

    def __init__(self, gui, tep_trang_thai, in_ra=print):
        self.gui = gui
        self.in_ra = in_ra
        self.tep = Path(tep_trang_thai)
        self.nhan_vien, self.lich, self.gio_lam, self.mat_khau = {}, {}, {}, {}
        self.cau_hinh = {"tuKhoaSau": 5, "soLanSaiToiDa": 3}
        self.loi_cau_hinh = ""
        self.cua_mo = False
        self.dong_luc = None
        self.dang_ky = None
        self.ts_cuoi = 0
        self.luu = {"stt": 0, "soLanSai": 0, "khoaThietBi": False, "luotDau": {}}
        if self.tep.exists():
            self.luu.update(json.loads(self.tep.read_text(encoding="utf-8")))
        # Bản cũ lưu khóa HMAC ở "khoa" và "muoi". Bỏ hết; mật khẩu giờ lấy từ thuộc tính matKhau trên ThingsBoard.
        if "muoi" in self.luu:
            self.luu.pop("muoi")
            self.luu.pop("khoa", None)
            self._ghi()

    # --- lưu trữ và báo lên ---

    def _ghi(self):
        self.tep.write_text(json.dumps(self.luu, ensure_ascii=False, indent=1), encoding="utf-8")

    def co_mat_khau_admin(self):
        """False: đang dùng mật khẩu mặc định."""
        return "ADMIN" in self.mat_khau

    def _dung_mat_khau(self, ma, mat_khau):
        luu = self.mat_khau.get(ma, MAT_KHAU_MAC_DINH if ma == "ADMIN" else "")
        return bool(mat_khau) and mat_khau == luu

    def dung_mat_khau_admin(self, mat_khau):
        return self._dung_mat_khau("ADMIN", mat_khau)

    def bao_thuoc_tinh(self):
        self.gui("thuoc_tinh", {"phienBanFirmware": "gia-lap", "phienBanLich": self.lich.get("phienBan", 0), "loiCauHinh": self.loi_cau_hinh})

    def bao_trang_thai(self):
        self.gui("trang_thai", {"cua": "mo" if self.cua_mo else "dong", "khoaThietBi": self.luu["khoaThietBi"], "soLanSai": self.luu["soLanSai"], "rssi": -58})

    def _su_kien(self, su_kien, ma, phuong_thuc, ket_qua, gio_cong="khong_tinh", ts=None):
        ts = max(ts or int(time.time() * 1000), self.ts_cuoi + 1)
        self.ts_cuoi = ts
        self.luu["stt"] += 1
        self._ghi()
        self.gui("su_kien", (ts, {"stt": self.luu["stt"], "suKien": su_kien, "maNV": ma, "phuongThuc": phuong_thuc, "ketQua": ket_qua, "gioCong": gio_cong}))
        self.in_ra(f"[{datetime.fromtimestamp(ts / 1000, MUI_GIO):%d/%m %H:%M:%S}] {su_kien} {ma or '?'} {phuong_thuc} {ket_qua} {gio_cong}")

    # --- cấu hình ---

    def nhan_cau_hinh(self, moi):
        try:
            if "nhanVien" in moi:
                if not all(isinstance(ten, str) and re.fullmatch("[A-Z0-9]{1,8}", ma) and ma != "ADMIN" for ma, ten in moi["nhanVien"].items()):
                    raise ValueError("nhanVien")
            if "lichVaoCua" in moi:
                lich = moi["lichVaoCua"]
                for khung in [*lich["macDinh"], *(k for ds in lich.get("rieng", {}).values() for k in ds)]:
                    if not set(khung["ngay"]) <= set(range(1, 8)) or phut(khung["tu"]) >= phut(khung["den"]):
                        raise ValueError("lichVaoCua")
            if "gioLam" in moi:
                for g in [moi["gioLam"], *moi["gioLam"].get("rieng", {}).values()]:
                    if phut(g["vao"]) >= phut(g["ra"]) or int(g["treToiDa"]) < 0:
                        raise ValueError("gioLam")
            for ten, toi_da in (("tuKhoaSau", 60), ("soLanSaiToiDa", 10)):
                if not 1 <= moi.get("cauHinh", {}).get(ten, 1) <= toi_da:
                    raise ValueError("cauHinh")
            if not 0.3 <= moi.get("cauHinh", {}).get("nguongMat", 0.5) <= 0.95:
                raise ValueError("cauHinh")
            if "matKhau" in moi:
                nv = moi.get("nhanVien", self.nhan_vien)
                if not all((ma == "ADMIN" or ma in nv) and mat_khau_hop_le(mk) for ma, mk in moi["matKhau"].items()):
                    raise ValueError("matKhau")
        except (ValueError, KeyError, TypeError, AttributeError) as loi:
            self.loi_cau_hinh = f"Cấu hình sai: {loi}"
            self.bao_thuoc_tinh()
            return
        self.nhan_vien = moi.get("nhanVien", self.nhan_vien)
        self.lich = moi.get("lichVaoCua", self.lich)
        self.gio_lam = moi.get("gioLam", self.gio_lam)
        self.mat_khau = dict(moi.get("matKhau", self.mat_khau))
        self.cau_hinh = {**self.cau_hinh, **moi.get("cauHinh", {})}
        self.loi_cau_hinh = ""
        self.bao_thuoc_tinh()

    def trong_lich(self, ma, luc):
        khung_gio = self.lich.get("rieng", {}).get(ma, self.lich.get("macDinh", []))
        p = luc.hour * 60 + luc.minute
        return any(luc.isoweekday() in k["ngay"] and phut(k["tu"]) <= p <= phut(k["den"]) for k in khung_gio)

    def _phan_loai(self, ma, luc):
        g = self.gio_lam.get("rieng", {}).get(ma, self.gio_lam)
        if not g:
            return "dung_gio"
        p, ngay = luc.hour * 60 + luc.minute, f"{luc:%Y-%m-%d}"
        if self.luu["luotDau"].get(ma) != ngay:
            self.luu["luotDau"][ma] = ngay
            return "di_muon" if p > phut(g["vao"]) + g["treToiDa"] else "dung_gio"
        return "ve_som" if p < phut(g["ra"]) else "dung_gio"

    # --- cửa và khóa ---

    def mo_cua(self):
        self.cua_mo = True
        self.dong_luc = time.time() + self.cau_hinh["tuKhoaSau"]
        self.bao_trang_thai()

    def khoa_cua(self):
        self.cua_mo = False
        self.dong_luc = None
        self.bao_trang_thai()

    def chay(self):
        """Gọi đều đặn để tự đóng cửa và kết thúc đăng ký."""
        if self.cua_mo and self.dong_luc and time.time() >= self.dong_luc:
            self.khoa_cua()
        if self.dang_ky and time.time() >= self.dang_ky[2]:
            ma, phuong_thuc, _ = self.dang_ky
            self.dang_ky = None
            self._su_kien("dang_ky", ma, phuong_thuc, "thanh_cong")

    def _dung(self):
        self.luu["soLanSai"] = 0
        self._ghi()

    def _sai(self, phuong_thuc, ma="", ts=None):
        self.luu["soLanSai"] += 1
        self._su_kien("xac_thuc", ma, phuong_thuc, "sai", ts=ts)
        if self.luu["soLanSai"] >= self.cau_hinh["soLanSaiToiDa"] and not self.luu["khoaThietBi"]:
            self.luu["khoaThietBi"] = True
            self.cua_mo = False
            self._su_kien("khoa_thiet_bi", "", phuong_thuc, "sai")
        self._ghi()
        self.bao_trang_thai()

    def _xac_thuc(self, ma, phuong_thuc, mat_khau=None, ts=None):
        """Chung cho vân tay, khuôn mặt và trang mở cửa (mat_khau khác None). Trả về (mã lỗi hoặc None, giờ công)."""
        luc = datetime.fromtimestamp((ts or time.time() * 1000) / 1000, MUI_GIO)
        if self.luu["khoaThietBi"]:
            self._su_kien("xac_thuc", ma if ma in self.nhan_vien else "", phuong_thuc, "tu_choi_dang_khoa", ts=ts)
            return "dang_khoa", None
        if ma not in self.nhan_vien:
            self._sai(phuong_thuc, ts=ts)
            return "khong_co_nhan_vien", None
        if mat_khau is not None and not self._dung_mat_khau(ma, mat_khau):
            self._sai(phuong_thuc, ma, ts=ts)
            return "sai_mat_khau", None
        self._dung()
        if not self.trong_lich(ma, luc):
            self._su_kien("xac_thuc", ma, phuong_thuc, "tu_choi_ngoai_lich", ts=ts)
            return "ngoai_lich", None
        gio_cong = self._phan_loai(ma, luc)
        self._su_kien("xac_thuc", ma, phuong_thuc, "thanh_cong", gio_cong, ts=ts)
        if ts is None:
            self.mo_cua()
        return None, gio_cong

    def cham_cong(self, ma, phuong_thuc, ts=None):
        self._xac_thuc(ma, phuong_thuc, ts=ts)

    def mo_cua_wifi(self, ma, mat_khau):
        """Nhân viên mở cửa bằng trang trên bo. Có tính giờ công như vân tay, khuôn mặt."""
        loi, gio_cong = self._xac_thuc(ma, "wifi", mat_khau)
        return {"ok": False, "loi": loi} if loi else {"ok": True, "ten": self.nhan_vien[ma], "gioCong": gio_cong}

    def het_gio_cho(self, phuong_thuc):
        self._su_kien("xac_thuc", "", phuong_thuc, "het_gio_cho")

    def ban_phim(self, mat_khau):
        if self.luu["khoaThietBi"]:
            return self._su_kien("xac_thuc", "", "ban_phim", "tu_choi_dang_khoa")
        if not self.dung_mat_khau_admin(mat_khau):
            return self._sai("ban_phim")
        self._dung()
        self._su_kien("xac_thuc", "ADMIN", "ban_phim", "thanh_cong")
        self.mo_cua()

    # --- lệnh từ dashboard ---

    def xu_ly_lenh(self, lenh, p):
        if lenh != "moCua" and lenh not in LENH_QUAN_TRI:
            return {"ok": False, "loi": "khong_ho_tro"}
        p = p if isinstance(p, dict) else {}
        nguoi, doi_tuong = p.get("nguoi", ""), p.get("doiTuong", "")
        # Mọi lệnh RPC là của quản trị viên, không cần mật khẩu. Nhân viên mở cửa bằng trang trên bo (mo_cua_wifi).
        if not all(isinstance(x, str) for x in (nguoi, doi_tuong)) or (lenh == "moCua" and nguoi not in ("", "ADMIN")):
            return {"ok": False, "loi": "sai_tham_so"}
        if self.luu["khoaThietBi"] and lenh != "moKhoaThietBi":
            return {"ok": False, "loi": "dang_khoa"}
        return self._thuc_hien(lenh, doi_tuong)

    def _thuc_hien(self, lenh, doi_tuong):
        if lenh == "moCua":
            self._su_kien("xac_thuc", "ADMIN", "web", "thanh_cong")
            self.mo_cua()
        elif lenh == "khoaCua":
            self._su_kien("dieu_khien", "ADMIN", "web", "thanh_cong")
            self.khoa_cua()
        elif lenh == "moKhoaThietBi":
            self.luu["khoaThietBi"] = False
            self.luu["soLanSai"] = 0
            self._su_kien("mo_khoa_thiet_bi", "ADMIN", "web", "thanh_cong")
            self.bao_trang_thai()
        else:
            if doi_tuong not in self.nhan_vien:
                return {"ok": False, "loi": "khong_co_nhan_vien"}
            if lenh in ("dangKyKhuonMat", "dangKyVanTay"):
                if self.dang_ky:
                    return {"ok": False, "loi": "dang_ban"}
                self.dang_ky = (doi_tuong, "khuon_mat" if lenh == "dangKyKhuonMat" else "van_tay", time.time() + 4)
            else:  # xoaNhanVien; mật khẩu nằm trong thuộc tính matKhau, dashboard tự bỏ mã đó
                self.luu["luotDau"].pop(doi_tuong, None)
                self._su_kien("dieu_khien", doi_tuong, "web", "thanh_cong")
        self._ghi()
        return {"ok": True}
