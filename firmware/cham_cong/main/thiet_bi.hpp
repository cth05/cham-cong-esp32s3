#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Một dòng lịch sử, đúng các trường ở mục 2 của api/thingsboard_api.md. Cỡ cố định để lưu thẳng vào flash.
struct SuKien {
    int64_t ts;  // ms UTC; nhỏ hơn TS_HOP_LE nghĩa là lúc đó chưa có giờ và đây là số ms từ lúc bật nguồn
    uint32_t stt;
    char su_kien[20];
    char ma_nv[12];
    char phuong_thuc[12];
    char ket_qua[24];
    char gio_cong[12];
};

static constexpr int64_t TS_HOP_LE = 1767225600000;  // 01/01/2026

// Những gì logic cần từ phần cứng và mạng. Bản thật nằm ở main.cpp.
class NenTang {
public:
    virtual ~NenTang() = default;
    virtual int64_t gio_ms() = 0;      // giờ UTC, hoặc 0 khi chưa có giờ
    virtual int64_t dong_ho_ms() = 0;  // ms từ lúc bật nguồn, không bao giờ chạy lùi
    virtual int rssi() = 0;

    virtual bool doc(const std::string &ten, std::string &gia_tri) = 0;
    virtual void ghi(const std::string &ten, const std::string &gia_tri) = 0;
    virtual void xoa(const std::string &ten) = 0;

    virtual void gui_su_kien(const SuKien &sk) = 0;
    virtual void gui_trang_thai(const std::string &json) = 0;
    virtual void gui_thuoc_tinh(const std::string &json) = 0;

    virtual void dat_cua(bool mo) = 0;
    virtual bool bat_dau_dang_ky(const std::string &ma, const char *phuong_thuc) = 0;  // false: chưa có cảm biến này
    virtual void xoa_sinh_trac(const std::string &ma) = 0;
};

// Logic của thiết bị chấm công. Phải cho kết quả giống gia_lap/thiet_bi.py; kiểm tra bằng thu_cham_cong/doi_chieu.py.
// Không an toàn khi gọi từ nhiều task: chỉ task chính được gọi.
class ThietBi {
public:
    ThietBi(NenTang &nt, const char *phien_ban);

    void bao_thuoc_tinh();
    void bao_trang_thai();
    void nhan_cau_hinh(const std::string &json);
    std::string xu_ly_lenh(const std::string &json);  // trả về nội dung trả lời RPC
    void cham_cong(const std::string &ma, const char *phuong_thuc);
    std::string mo_cua_wifi(const std::string &ma, const std::string &mat_khau);  // trang mở cửa trên bo; có tính giờ công
    void ban_phim(const std::string &mat_khau);
    void het_gio_cho(const char *phuong_thuc);  // bắt đầu quét nhưng không có ai
    std::string dang_ky(const std::string &ma, const char *phuong_thuc);  // trả lời giống lệnh RPC
    void ket_thuc_dang_ky(const char *ket_qua);
    void chay();

    bool co_mat_khau_admin() const { return m_ch.mat_khau.count("ADMIN"); }  // false: đang dùng mật khẩu mặc định
    bool dung_mat_khau_admin(const std::string &mat_khau) const { return dung_mat_khau("ADMIN", mat_khau); }
    bool dang_khoa() const { return m_khoa; }
    bool cua_mo() const { return m_cua_mo; }
    const std::map<std::string, std::string> &nhan_vien() const { return m_ch.nhan_vien; }
    float nguong_mat() const { return m_ch.nguong_mat; }
    int tu_khoa_sau() const { return m_ch.tu_khoa_sau; }  // số giây cửa mở

private:
    struct KhungGio {
        uint8_t ngay;  // bit 1 là thứ Hai, bit 7 là Chủ nhật
        int tu, den;   // phút trong ngày
    };
    struct GioLam {
        int vao, ra, tre;
    };
    struct CauHinh {
        std::map<std::string, std::string> nhan_vien;
        std::map<std::string, std::string> mat_khau;  // thuộc tính dùng chung matKhau, lưu dạng chữ
        std::vector<KhungGio> lich_chung;
        std::map<std::string, std::vector<KhungGio>> lich_rieng;
        int phien_ban_lich = 0;
        bool co_gio_lam = false;
        GioLam gio_chung = {};
        std::map<std::string, GioLam> gio_rieng;
        int tu_khoa_sau = 5;
        int so_lan_sai = 3;
        float nguong_mat = 0.5f;
    };
    struct ThoiDiem {
        int thu, phut;
        uint32_t ngay;  // ví dụ 20261217
    };

    static bool doc_khung(const void *ds, std::vector<KhungGio> &ra);
    static bool doc_gio(const void *o, GioLam &ra);
    static const char *doc_cau_hinh(const void *goc, CauHinh &ch, bool kiem_ma);
    static ThoiDiem doi_gio(int64_t ts);

    bool trong_lich(const std::string &ma, const ThoiDiem &luc) const;
    const char *phan_loai(const std::string &ma, const ThoiDiem &luc);
    void su_kien(const char *loai, const std::string &ma, const char *phuong_thuc, const char *ket_qua, const char *gio_cong = "khong_tinh");
    void dung();
    void sai(const char *phuong_thuc, const std::string &ma = "");
    const char *xac_thuc(const std::string &ma, const char *phuong_thuc, const std::string *mat_khau, const char *&gio_cong);
    void mo_cua();
    void khoa_cua();
    std::string thuc_hien(const std::string &lenh, const std::string &doi_tuong);

    bool dung_mat_khau(const std::string &ma, const std::string &mat_khau) const;
    void luu_so(const char *ten, uint32_t gia_tri);
    uint32_t doc_so(const char *ten);

    NenTang &m_nt;
    const char *m_phien_ban;
    CauHinh m_ch;
    std::string m_loi_cau_hinh;
    std::string m_dk_ma, m_dk_phuong_thuc;
    bool m_cua_mo = false;
    int64_t m_dong_luc = 0;
    int64_t m_ts_cuoi = 0;
    uint32_t m_stt = 0;
    int m_so_lan_sai = 0;
    bool m_khoa = false;
};
