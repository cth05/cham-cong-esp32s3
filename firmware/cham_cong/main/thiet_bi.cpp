#include "thiet_bi.hpp"
#include "cJSON.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

static constexpr int64_t MUI_GIO_S = 7 * 3600;
static const char *const MAT_KHAU_MAC_DINH = "123456";  // mật khẩu quản trị khi chưa đặt
static const char *const CAC_MUC[] = {"nhanVien", "lichVaoCua", "gioLam", "cauHinh", "matKhau"};
static const char *const LENH_QUAN_TRI[] = {"khoaCua", "moKhoaThietBi", "dangKyKhuonMat", "dangKyVanTay", "xoaNhanVien"};

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

static Json phan_tich(const std::string &s)
{
    return Json(cJSON_ParseWithLength(s.data(), s.size()), cJSON_Delete);
}

static std::string thanh_chuoi(const cJSON *o)
{
    char *s = cJSON_PrintUnformatted(o);
    std::string ra = s ? s : "{}";
    cJSON_free(s);
    return ra;
}

// Mật khẩu lưu dạng chữ thường, chỉ gồm chữ số, từ 6 đến 8 số (bàn phím nhận tối đa 8 số).
static bool mat_khau_hop_le(const std::string &mk)
{
    return mk.size() >= 6 && mk.size() <= 8 && std::all_of(mk.begin(), mk.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Mã còn được dùng làm tên khóa trong flash nên phải đúng dạng trước khi tra cứu.
static bool ma_hop_le(const std::string &ma)
{
    return !ma.empty() && ma.size() <= 8 && std::all_of(ma.begin(), ma.end(), [](char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
}

static bool doc_phut(const cJSON *o, int &ra)
{
    int gio, phut;
    char thua;
    if (!cJSON_IsString(o) || sscanf(o->valuestring, "%d:%d%c", &gio, &phut, &thua) != 2 || gio < 0 || gio > 23 || phut < 0 || phut > 59) {
        return false;
    }
    ra = gio * 60 + phut;
    return true;
}

static bool doc_nguyen(const cJSON *o, int nho_nhat, int lon_nhat, int &ra)
{
    if (!cJSON_IsNumber(o) || o->valuedouble != o->valueint || o->valueint < nho_nhat || o->valueint > lon_nhat) {
        return false;
    }
    ra = o->valueint;
    return true;
}

static std::string tra_loi(const char *loi)
{
    return loi ? std::string("{\"ok\":false,\"loi\":\"") + loi + "\"}" : "{\"ok\":true}";
}

// --- khởi động, lưu trữ ---

ThietBi::ThietBi(NenTang &nt, const char *phien_ban) : m_nt(nt), m_phien_ban(phien_ban)
{
    m_stt = doc_so("stt");
    m_so_lan_sai = doc_so("sai");
    m_khoa = doc_so("khoa");
    for (const char *muc : CAC_MUC) {
        std::string s;
        if (m_nt.doc(std::string("ch.") + muc, s)) {
            Json goc(cJSON_CreateObject(), cJSON_Delete);
            cJSON_AddItemToObject(goc.get(), muc, cJSON_ParseWithLength(s.data(), s.size()));
            CauHinh moi = m_ch;
            if (!doc_cau_hinh(goc.get(), moi, false)) {
                m_ch = std::move(moi);
            }
        }
    }
    // Bản 0.2.0 lưu khóa HMAC "k.<mã>" và "muoi". Bỏ hết; mật khẩu giờ lấy từ thuộc tính matKhau trên ThingsBoard.
    std::string cu;
    if (m_nt.doc("muoi", cu)) {
        m_nt.xoa("muoi");
        m_nt.xoa("k.ADMIN");
        for (const auto &nv : m_ch.nhan_vien) {
            m_nt.xoa("k." + nv.first);
        }
    }
}

uint32_t ThietBi::doc_so(const char *ten)
{
    std::string s;
    return m_nt.doc(ten, s) ? strtoul(s.c_str(), nullptr, 10) : 0;
}

void ThietBi::luu_so(const char *ten, uint32_t gia_tri)
{
    m_nt.ghi(ten, std::to_string(gia_tri));
}

bool ThietBi::dung_mat_khau(const std::string &ma, const std::string &mat_khau) const
{
    auto i = m_ch.mat_khau.find(ma);
    const std::string luu = i != m_ch.mat_khau.end() ? i->second : ma == "ADMIN" ? MAT_KHAU_MAC_DINH : "";
    return !mat_khau.empty() && mat_khau == luu;
}

// --- báo lên ThingsBoard ---

void ThietBi::bao_thuoc_tinh()
{
    Json o(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(o.get(), "phienBanFirmware", m_phien_ban);
    cJSON_AddNumberToObject(o.get(), "phienBanLich", m_ch.phien_ban_lich);
    cJSON_AddStringToObject(o.get(), "loiCauHinh", m_loi_cau_hinh.c_str());
    m_nt.gui_thuoc_tinh(thanh_chuoi(o.get()));
}

void ThietBi::bao_trang_thai()
{
    Json o(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(o.get(), "cua", m_cua_mo ? "mo" : "dong");
    cJSON_AddBoolToObject(o.get(), "khoaThietBi", m_khoa);
    cJSON_AddNumberToObject(o.get(), "soLanSai", m_so_lan_sai);
    cJSON_AddNumberToObject(o.get(), "rssi", m_nt.rssi());
    m_nt.gui_trang_thai(thanh_chuoi(o.get()));
}

void ThietBi::su_kien(const char *loai, const std::string &ma, const char *phuong_thuc, const char *ket_qua, const char *gio_cong)
{
    int64_t ts = m_nt.gio_ms();
    if (!ts) {
        ts = m_nt.dong_ho_ms();
    }
    m_ts_cuoi = ts = std::max(ts, m_ts_cuoi + 1);
    luu_so("stt", ++m_stt);
    SuKien sk = {};
    sk.ts = ts;
    sk.stt = m_stt;
    strlcpy(sk.su_kien, loai, sizeof(sk.su_kien));
    strlcpy(sk.ma_nv, ma.c_str(), sizeof(sk.ma_nv));
    strlcpy(sk.phuong_thuc, phuong_thuc, sizeof(sk.phuong_thuc));
    strlcpy(sk.ket_qua, ket_qua, sizeof(sk.ket_qua));
    strlcpy(sk.gio_cong, gio_cong, sizeof(sk.gio_cong));
    m_nt.gui_su_kien(sk);
}

// --- cấu hình ---

bool ThietBi::doc_khung(const void *ds_, std::vector<KhungGio> &ra)
{
    const cJSON *ds = (const cJSON *)ds_, *k, *n;
    ra.clear();
    if (!cJSON_IsArray(ds)) {
        return false;
    }
    cJSON_ArrayForEach(k, ds) {
        KhungGio kg = {};
        const cJSON *ngay = cJSON_GetObjectItemCaseSensitive(k, "ngay");
        if (!cJSON_IsArray(ngay)) {
            return false;
        }
        cJSON_ArrayForEach(n, ngay) {
            int so;
            if (!doc_nguyen(n, 1, 7, so)) {
                return false;
            }
            kg.ngay |= 1 << so;
        }
        if (!doc_phut(cJSON_GetObjectItemCaseSensitive(k, "tu"), kg.tu) || !doc_phut(cJSON_GetObjectItemCaseSensitive(k, "den"), kg.den) || kg.tu >= kg.den) {
            return false;
        }
        ra.push_back(kg);
    }
    return true;
}

bool ThietBi::doc_gio(const void *o_, GioLam &g)
{
    const cJSON *o = (const cJSON *)o_;
    return doc_phut(cJSON_GetObjectItemCaseSensitive(o, "vao"), g.vao) && doc_phut(cJSON_GetObjectItemCaseSensitive(o, "ra"), g.ra) && g.vao < g.ra &&
           doc_nguyen(cJSON_GetObjectItemCaseSensitive(o, "treToiDa"), 0, 1440, g.tre);
}

// Trả về tên mục sai, hoặc nullptr khi mọi mục đều đúng. Chỉ dùng `ch` khi kết quả là nullptr.
// kiem_ma: khóa của matKhau phải là ADMIN hoặc mã có trong nhanVien. Không kiểm khi đọc lại từ flash,
// vì nhanVien có thể đã đổi sau đó và mật khẩu không được mất khi khởi động lại.
const char *ThietBi::doc_cau_hinh(const void *goc_, CauHinh &ch, bool kiem_ma)
{
    const cJSON *goc = (const cJSON *)goc_, *x;
    if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(goc, "nhanVien")) {
        if (!cJSON_IsObject(o)) {
            return "nhanVien";
        }
        ch.nhan_vien.clear();
        cJSON_ArrayForEach(x, o) {
            if (!cJSON_IsString(x) || !ma_hop_le(x->string) || !strcmp(x->string, "ADMIN")) {
                return "nhanVien";
            }
            ch.nhan_vien[x->string] = x->valuestring;
        }
    }
    if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(goc, "lichVaoCua")) {
        const cJSON *rieng = cJSON_GetObjectItemCaseSensitive(o, "rieng");
        ch.lich_rieng.clear();
        ch.phien_ban_lich = 0;
        const cJSON *pb = cJSON_GetObjectItemCaseSensitive(o, "phienBan");
        if (!doc_khung(cJSON_GetObjectItemCaseSensitive(o, "macDinh"), ch.lich_chung) || (rieng && !cJSON_IsObject(rieng)) ||
            (pb && !doc_nguyen(pb, 0, INT32_MAX, ch.phien_ban_lich))) {
            return "lichVaoCua";
        }
        cJSON_ArrayForEach(x, rieng) {
            if (!doc_khung(x, ch.lich_rieng[x->string])) {
                return "lichVaoCua";
            }
        }
    }
    if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(goc, "gioLam")) {
        const cJSON *rieng = cJSON_GetObjectItemCaseSensitive(o, "rieng");
        ch.gio_rieng.clear();
        if (!doc_gio(o, ch.gio_chung) || (rieng && !cJSON_IsObject(rieng))) {
            return "gioLam";
        }
        ch.co_gio_lam = true;
        cJSON_ArrayForEach(x, rieng) {
            if (!doc_gio(x, ch.gio_rieng[x->string])) {
                return "gioLam";
            }
        }
    }
    if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(goc, "cauHinh")) {
        const cJSON *tu_khoa = cJSON_GetObjectItemCaseSensitive(o, "tuKhoaSau"), *lan_sai = cJSON_GetObjectItemCaseSensitive(o, "soLanSaiToiDa"),
                    *nguong = cJSON_GetObjectItemCaseSensitive(o, "nguongMat");
        if (!cJSON_IsObject(o) || (tu_khoa && !doc_nguyen(tu_khoa, 1, 60, ch.tu_khoa_sau)) || (lan_sai && !doc_nguyen(lan_sai, 1, 10, ch.so_lan_sai)) ||
            (nguong && (!cJSON_IsNumber(nguong) || nguong->valuedouble < 0.3 || nguong->valuedouble > 0.95))) {
            return "cauHinh";
        }
        if (nguong) {
            ch.nguong_mat = nguong->valuedouble;
        }
    }
    if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(goc, "matKhau")) {
        if (!cJSON_IsObject(o)) {
            return "matKhau";
        }
        ch.mat_khau.clear();
        cJSON_ArrayForEach(x, o) {
            bool ma_dung = kiem_ma ? !strcmp(x->string, "ADMIN") || ch.nhan_vien.count(x->string) : ma_hop_le(x->string);
            if (!ma_dung || !cJSON_IsString(x) || !mat_khau_hop_le(x->valuestring)) {
                return "matKhau";
            }
            ch.mat_khau[x->string] = x->valuestring;
        }
    }
    return nullptr;
}

void ThietBi::nhan_cau_hinh(const std::string &json)
{
    Json goc = phan_tich(json);
    const cJSON *chung = cJSON_GetObjectItemCaseSensitive(goc.get(), "shared");
    const cJSON *moi = chung ? chung : goc.get();
    CauHinh ch = m_ch;
    const char *sai = cJSON_IsObject(moi) ? doc_cau_hinh(moi, ch, true) : "JSON";
    if (sai) {
        m_loi_cau_hinh = std::string("Cấu hình sai: ") + sai;
    } else {
        m_ch = std::move(ch);
        m_loi_cau_hinh.clear();
        for (const char *muc : CAC_MUC) {
            if (const cJSON *o = cJSON_GetObjectItemCaseSensitive(moi, muc)) {
                std::string ten = std::string("ch.") + muc, cu, s = thanh_chuoi(o);
                if (!m_nt.doc(ten, cu) || cu != s) {
                    m_nt.ghi(ten, s);
                }
            }
        }
    }
    bao_thuoc_tinh();
}

// --- lịch và giờ công ---

ThietBi::ThoiDiem ThietBi::doi_gio(int64_t ts)
{
    time_t s = ts / 1000 + MUI_GIO_S;
    tm t;
    gmtime_r(&s, &t);
    return {t.tm_wday ? t.tm_wday : 7, t.tm_hour * 60 + t.tm_min, (uint32_t)((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday)};
}

bool ThietBi::trong_lich(const std::string &ma, const ThoiDiem &luc) const
{
    auto r = m_ch.lich_rieng.find(ma);
    const auto &ds = r != m_ch.lich_rieng.end() ? r->second : m_ch.lich_chung;
    return std::any_of(ds.begin(), ds.end(), [&](const KhungGio &k) { return (k.ngay >> luc.thu & 1) && k.tu <= luc.phut && luc.phut <= k.den; });
}

const char *ThietBi::phan_loai(const std::string &ma, const ThoiDiem &luc)
{
    auto r = m_ch.gio_rieng.find(ma);
    if (r == m_ch.gio_rieng.end() && !m_ch.co_gio_lam) {
        return "dung_gio";
    }
    const GioLam &g = r != m_ch.gio_rieng.end() ? r->second : m_ch.gio_chung;
    std::string ten = "l." + ma;
    if (doc_so(ten.c_str()) != luc.ngay) {
        luu_so(ten.c_str(), luc.ngay);
        return luc.phut > g.vao + g.tre ? "di_muon" : "dung_gio";
    }
    return luc.phut < g.ra ? "ve_som" : "dung_gio";
}

// --- cửa và khóa ---

void ThietBi::mo_cua()
{
    m_cua_mo = true;
    m_dong_luc = m_nt.dong_ho_ms() + m_ch.tu_khoa_sau * 1000;
    m_nt.dat_cua(true);
    bao_trang_thai();
}

void ThietBi::khoa_cua()
{
    m_cua_mo = false;
    m_nt.dat_cua(false);
    bao_trang_thai();
}

void ThietBi::chay()
{
    if (m_cua_mo && m_nt.dong_ho_ms() >= m_dong_luc) {
        khoa_cua();
    }
}

void ThietBi::dung()
{
    if (m_so_lan_sai) {
        m_so_lan_sai = 0;
        luu_so("sai", 0);
    }
}

void ThietBi::sai(const char *phuong_thuc, const std::string &ma)
{
    luu_so("sai", ++m_so_lan_sai);
    su_kien("xac_thuc", ma, phuong_thuc, "sai");
    if (m_so_lan_sai >= m_ch.so_lan_sai && !m_khoa) {
        m_khoa = true;
        luu_so("khoa", 1);
        m_cua_mo = false;
        m_nt.dat_cua(false);
        su_kien("khoa_thiet_bi", "", phuong_thuc, "sai");
    }
    bao_trang_thai();
}

// Chung cho vân tay, khuôn mặt và trang mở cửa (mat_khau khác nullptr). Trả về mã lỗi, hoặc nullptr khi đã mở cửa.
const char *ThietBi::xac_thuc(const std::string &ma, const char *phuong_thuc, const std::string *mat_khau, const char *&gio_cong)
{
    if (m_khoa) {
        su_kien("xac_thuc", m_ch.nhan_vien.count(ma) ? ma : "", phuong_thuc, "tu_choi_dang_khoa");
        return "dang_khoa";
    }
    if (!m_ch.nhan_vien.count(ma)) {
        sai(phuong_thuc);
        return "khong_co_nhan_vien";
    }
    if (mat_khau && !dung_mat_khau(ma, *mat_khau)) {
        sai(phuong_thuc, ma);
        return "sai_mat_khau";
    }
    dung();
    int64_t gio = m_nt.gio_ms();
    if (!gio) {
        su_kien("xac_thuc", ma, phuong_thuc, "tu_choi_chua_co_gio");
        return "chua_co_gio";
    }
    ThoiDiem luc = doi_gio(gio);
    if (!trong_lich(ma, luc)) {
        su_kien("xac_thuc", ma, phuong_thuc, "tu_choi_ngoai_lich");
        return "ngoai_lich";
    }
    gio_cong = phan_loai(ma, luc);
    su_kien("xac_thuc", ma, phuong_thuc, "thanh_cong", gio_cong);
    mo_cua();
    return nullptr;
}

void ThietBi::cham_cong(const std::string &ma, const char *phuong_thuc)
{
    const char *gio_cong;
    xac_thuc(ma, phuong_thuc, nullptr, gio_cong);
}

std::string ThietBi::mo_cua_wifi(const std::string &ma, const std::string &mat_khau)
{
    const char *gio_cong = "";
    const char *loi = xac_thuc(ma, "wifi", &mat_khau, gio_cong);
    if (loi) {
        return tra_loi(loi);
    }
    Json o(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddBoolToObject(o.get(), "ok", true);
    cJSON_AddStringToObject(o.get(), "ten", m_ch.nhan_vien[ma].c_str());
    cJSON_AddStringToObject(o.get(), "gioCong", gio_cong);
    return thanh_chuoi(o.get());
}

void ThietBi::ban_phim(const std::string &mat_khau)
{
    if (m_khoa) {
        return su_kien("xac_thuc", "", "ban_phim", "tu_choi_dang_khoa");
    }
    if (!dung_mat_khau_admin(mat_khau)) {
        return sai("ban_phim");
    }
    dung();
    su_kien("xac_thuc", "ADMIN", "ban_phim", "thanh_cong");
    mo_cua();
}

void ThietBi::het_gio_cho(const char *phuong_thuc)
{
    su_kien("xac_thuc", "", phuong_thuc, "het_gio_cho");
}

std::string ThietBi::dang_ky(const std::string &ma, const char *phuong_thuc)
{
    if (!m_ch.nhan_vien.count(ma)) {
        return tra_loi("khong_co_nhan_vien");
    }
    if (!m_dk_ma.empty()) {
        return tra_loi("dang_ban");
    }
    if (!m_nt.bat_dau_dang_ky(ma, phuong_thuc)) {
        return tra_loi("khong_ho_tro");
    }
    m_dk_ma = ma;
    m_dk_phuong_thuc = phuong_thuc;
    return tra_loi(nullptr);
}

void ThietBi::ket_thuc_dang_ky(const char *ket_qua)
{
    if (!m_dk_ma.empty()) {
        std::string ma = std::move(m_dk_ma);
        m_dk_ma.clear();
        su_kien("dang_ky", ma, m_dk_phuong_thuc.c_str(), ket_qua);
    }
}

// --- lệnh từ dashboard ---

std::string ThietBi::xu_ly_lenh(const std::string &json)
{
    Json goc = phan_tich(json);
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(goc.get(), "method");
    std::string lenh = cJSON_IsString(m) ? m->valuestring : "";
    if (lenh != "moCua" && std::none_of(std::begin(LENH_QUAN_TRI), std::end(LENH_QUAN_TRI), [&](const char *l) { return lenh == l; })) {
        return tra_loi("khong_ho_tro");
    }
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(goc.get(), "params");
    bool du = true;
    auto lay = [&](const char *ten) -> std::string {
        const cJSON *o = cJSON_GetObjectItemCaseSensitive(p, ten);
        du = du && (!o || cJSON_IsString(o));
        return cJSON_IsString(o) ? o->valuestring : "";
    };
    std::string nguoi = lay("nguoi"), doi_tuong = lay("doiTuong");
    // Mọi lệnh RPC là của quản trị viên, không cần mật khẩu. Nhân viên mở cửa bằng trang trên bo (mo_cua_wifi).
    if (!du || (lenh == "moCua" && !nguoi.empty() && nguoi != "ADMIN")) {
        return tra_loi("sai_tham_so");
    }
    if (m_khoa && lenh != "moKhoaThietBi") {
        return tra_loi("dang_khoa");
    }
    return thuc_hien(lenh, doi_tuong);
}

std::string ThietBi::thuc_hien(const std::string &lenh, const std::string &doi_tuong)
{
    if (lenh == "moCua") {
        su_kien("xac_thuc", "ADMIN", "web", "thanh_cong");
        mo_cua();
    } else if (lenh == "khoaCua") {
        su_kien("dieu_khien", "ADMIN", "web", "thanh_cong");
        khoa_cua();
    } else if (lenh == "moKhoaThietBi") {
        m_khoa = false;
        luu_so("khoa", 0);
        dung();
        su_kien("mo_khoa_thiet_bi", "ADMIN", "web", "thanh_cong");
        bao_trang_thai();
    } else {
        if (!m_ch.nhan_vien.count(doi_tuong)) {
            return tra_loi("khong_co_nhan_vien");
        }
        if (lenh == "dangKyKhuonMat" || lenh == "dangKyVanTay") {
            return dang_ky(doi_tuong, lenh == "dangKyKhuonMat" ? "khuon_mat" : "van_tay");
        }
        // xoaNhanVien. Mật khẩu nằm trong thuộc tính matKhau, dashboard tự bỏ mã đó khỏi thuộc tính.
        m_nt.xoa("l." + doi_tuong);
        m_nt.xoa_sinh_trac(doi_tuong);
        su_kien("dieu_khien", doi_tuong, "web", "thanh_cong");
    }
    return tra_loi(nullptr);
}
