// Widget chấm công cho ThingsBoard. Phần hiển thị chọn bằng settings.cheDo:
// dieu_khien, nhan_vien, lich, cau_hinh (quản trị viên), lich_su, chuyen_can (quản trị viên và quản lý).
// Nhân viên mở cửa bằng trang Wi-Fi trên bo (http://<địa chỉ bo>/), không qua ThingsBoard.
// Quy ước dữ liệu và lệnh: api/thingsboard_api.md

var NGAY = ['T2', 'T3', 'T4', 'T5', 'T6', 'T7', 'CN'];
var PHUONG_THUC = { van_tay: 'Vân tay', khuon_mat: 'Khuôn mặt', wifi: 'Wi-Fi', ban_phim: 'Bàn phím', web: 'Web', nut_nhan: 'Nút nhấn' };
var CHAM_CONG = ['van_tay', 'khuon_mat', 'wifi'];  // các phương thức được tính giờ công
var KET_QUA = { thanh_cong: ['Thành công', 'tot'], sai: ['Sai', 'xau'], tu_choi_ngoai_lich: ['Từ chối, ngoài lịch', 'canh'], tu_choi_dang_khoa: ['Từ chối, đang khóa', 'xau'], tu_choi_chua_co_gio: ['Từ chối, chưa có giờ', 'canh'], het_gio_cho: ['Hết thời gian chờ', 'canh'] };
var GIO_CONG = { dung_gio: ['Đúng giờ', 'tot'], di_muon: ['Đi muộn', 'canh'], ve_som: ['Về sớm', 'canh'], khong_tinh: ['', ''] };
var SU_KIEN = { xac_thuc: 'Xác thực', dieu_khien: 'Điều khiển', dang_ky: 'Đăng ký', khoa_thiet_bi: 'Thiết bị bị khóa', mo_khoa_thiet_bi: 'Mở khóa thiết bị' };
var LOI = {
    sai_mat_khau: 'Sai mật khẩu. Còi tại cửa sẽ kêu, sai 3 lần liên tiếp thì thiết bị bị khóa.', ngoai_lich: 'Ngoài lịch, bạn không được vào lúc này.',
    dang_khoa: 'Thiết bị đang bị khóa. Quản trị viên cần mở khóa trước.', khong_co_nhan_vien: 'Thiết bị chưa có mã nhân viên này.',
    sai_tham_so: 'Lệnh thiếu thông tin hoặc sai định dạng.', khong_ho_tro: 'Thiết bị không hỗ trợ lệnh này.', dang_ban: 'Thiết bị đang đăng ký cho người khác.',
    cua_mat_ket_noi: 'Không liên lạc được khóa cửa. Hãy kiểm tra bo khóa cửa.'
};
var KHOA_SU_KIEN = ['stt', 'suKien', 'maNV', 'phuongThuc', 'ketQua', 'gioCong'];
var GIOI_HAN = 5000;

var D = {};
var goc, capNhat;

// --- tiện ích ---

function el(the, thuoc, con) {
    var e = document.createElement(the);
    Object.keys(thuoc || {}).forEach(function (k) {
        var v = thuoc[k];
        if (k === 'text') { e.textContent = v; }
        else if (k.slice(0, 2) === 'on') { e.addEventListener(k.slice(2), v); }
        else if (v === true) { e.setAttribute(k, ''); }
        else if (v !== false && v !== null && v !== undefined) { e.setAttribute(k, v); }
    });
    (con || []).forEach(function (c) { if (c) { e.append(c); } });
    return e;
}
function nut(chu, lop, khi) { return el('button', { type: 'button', class: lop, text: chu, onclick: khi }); }
function nhan(cap) { return el('span', { class: 'nhan ' + cap[1], text: cap[0] }); }
function oNhap(ten, thuoc) { var i = el('input', thuoc); return { nhan: el('label', {}, [ten, i]), o: i }; }
function oChon(ten, ds, gia) {
    var s = el('select', {}, ds.map(function (d) { return el('option', { value: d[0], text: d[1] }); }));
    if (gia !== undefined) { s.value = gia; }
    return { nhan: el('label', {}, [ten, s]), o: s };
}
function bao(o, chu, lop) { o.className = 'bao ' + (lop || ''); o.textContent = chu || ''; }
function hua(quanSat) { return new Promise(function (xong, hong) { quanSat.subscribe(xong, hong); }); }
function chinhQuy(v) { return JSON.parse(JSON.stringify(v)); }
function tenNV(ma) { return ma === 'ADMIN' ? 'Quản trị viên' : (D.nhanVien || {})[ma] || ''; }
function maNV() { return Object.keys(D.nhanVien || {}).sort(); }
function dsNhanVien() { return maNV().map(function (m) { return [m, m + ' · ' + tenNV(m)]; }); }
function trucTuyen() { return D.active === true || D.active === 'true'; }
function phut(hhmm) { var p = hhmm.split(':'); return +p[0] * 60 + +p[1]; }

var dinhDang = new Intl.DateTimeFormat('en-GB', { timeZone: 'Asia/Ho_Chi_Minh', year: 'numeric', month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', second: '2-digit', hourCycle: 'h23' });
function luc(ts) {
    var p = {};
    dinhDang.formatToParts(new Date(+ts)).forEach(function (x) { p[x.type] = x.value; });
    return { ngay: p.year + '-' + p.month + '-' + p.day, gio: p.hour + ':' + p.minute, giay: p.hour + ':' + p.minute + ':' + p.second };
}
function dauNgay(ngay) { return Date.parse(ngay + 'T00:00:00+07:00'); }
function congNgay(ngay, n) { return luc(dauNgay(ngay) + n * 86400000).ngay; }
function thu(ngay) { return (new Date(ngay + 'T00:00:00Z').getUTCDay() + 6) % 7; }
function ngayViet(ngay) { var p = ngay.split('-'); return NGAY[thu(ngay)] + ' ' + p[2] + '/' + p[1] + '/' + p[0]; }

function taiCSV(ten, cot, hang) {
    var o = function (v) {
        v = String(v === undefined || v === null ? '' : v);
        // A leading = + - @ would run as a formula when the file is opened in Excel.
        if (/^[=+\-@\t]/.test(v)) { v = "'" + v; }
        return '"' + v.replace(/"/g, '""') + '"';
    };
    var noi = '﻿' + [cot].concat(hang).map(function (h) { return h.map(o).join(','); }).join('\r\n');
    var a = el('a', { href: URL.createObjectURL(new Blob([noi], { type: 'text/csv;charset=utf-8' })), download: ten });
    a.click();
    setTimeout(function () { URL.revokeObjectURL(a.href); }, 1000);
}
function bang(cot, hang, trong) {
    if (!hang.length) { return el('p', { class: 'phu', text: trong }); }
    return el('div', { class: 'bang' }, [el('table', {}, [
        el('thead', {}, [el('tr', {}, cot.map(function (c) { return el('th', { text: c }); }))]),
        el('tbody', {}, hang.map(function (h) { return el('tr', {}, h.map(function (o) { return el('td', {}, [o instanceof Node ? o : String(o)]); })); }))
    ])]);
}

// --- ThingsBoard ---

function thietBi() {
    var d = self.ctx.datasources[0];
    return d.entity && d.entity.id ? d.entity.id : { entityType: d.entityType, id: d.entityId };
}
function luuCauHinh(khoa, gia) {
    return hua(self.ctx.attributeService.saveEntityAttributes(thietBi(), 'SHARED_SCOPE', [{ key: khoa, value: gia }], { ignoreErrors: true }));
}
function laySuKien(tu, den) {
    return hua(self.ctx.attributeService.getEntityTimeseries(thietBi(), KHOA_SU_KIEN, tu, den, GIOI_HAN, 'NONE', undefined, 'DESC', true, { ignoreErrors: true })).then(function (kq) {
        var theo = {};
        KHOA_SU_KIEN.forEach(function (k) {
            (kq[k] || []).forEach(function (d) { (theo[d.ts] = theo[d.ts] || { ts: +d.ts })[k] = d.value; });
        });
        return Object.keys(theo).map(function (t) { return theo[t]; }).filter(function (s) { return s.suKien; }).sort(function (a, b) { return b.ts - a.ts; });
    });
}

// --- lệnh (mục 4 của tài liệu API) ---
// Bản không bảo mật: mọi lệnh RPC là của quản trị viên, không cần mật khẩu.

async function guiLenh(lenh, p) {
    if (!trucTuyen()) { throw new Error('Thiết bị đang mất kết nối, chưa gửi lệnh.'); }
    var kq;
    try {
        kq = await hua(self.ctx.deviceService.sendTwoWayRpcCommand(thietBi().id, { method: lenh, params: p, timeout: 5000 }, { ignoreErrors: true }));
    } catch (e) {
        if (e && e.status === 403) { throw new Error('Tài khoản này không có quyền gửi lệnh.'); }
        throw new Error('Thiết bị không phản hồi. Hãy kiểm tra kết nối rồi thử lại.');
    }
    if (!kq || !kq.ok) { throw new Error(LOI[kq && kq.loi] || 'Thiết bị báo lỗi không rõ.'); }
}

// Hộp hỏi xác nhận, có thể kèm ô mật khẩu mới, rồi chạy viec(matKhauMoi). Trả về true khi xong.
// <dialog> hiện trên mọi widget khác dù dashboard đặt widget trong khung có transform.
function hoi(tieuDe, moTa, viec, nhanMatKhau) {
    return new Promise(function (xong) {
        var moi = nhanMatKhau && oNhap(nhanMatKhau + ' (6 đến 8 chữ số)', { type: 'password', inputmode: 'numeric', autocomplete: 'new-password', maxlength: 8, required: true });
        var tb = el('p', { class: 'bao', role: 'status' });
        var gui = el('button', { type: 'submit', class: 'chinh', text: 'Xác nhận' });
        var d;
        // Browsers hold back the dialog's close event in a background tab, so clean up directly.
        function dong(ok) { if (d.isConnected) { d.close(); d.remove(); xong(ok); } }
        var form = el('form', {}, [el('h3', { text: tieuDe }), el('p', { class: 'phu', text: moTa }), moi && moi.nhan, tb,
            el('div', { class: 'hang' }, [nut('Hủy', '', function () { dong(false); }), gui])]);
        form.addEventListener('submit', async function (e) {
            e.preventDefault();
            if (moi && !/^[0-9]{6,8}$/.test(moi.o.value)) { bao(tb, 'Mật khẩu phải gồm 6 đến 8 chữ số.', 'xau'); moi.o.focus(); return; }
            gui.disabled = true;
            bao(tb, 'Đang gửi…');
            try {
                await viec(moi && moi.o.value);
                dong(true);
            } catch (loi) {
                bao(tb, loi.message, 'xau');
                (moi ? moi.o : gui).focus();
            }
            gui.disabled = false;
        });
        d = el('dialog', { onclose: function () { dong(false); } }, [form]);
        goc.append(d);
        d.showModal();
        (moi ? moi.o : gui).focus();
    });
}
function hoiVaGui(tieuDe, moTa, lenh, doiTuong) {
    return hoi(tieuDe, moTa, function () { return guiLenh(lenh, doiTuong ? { doiTuong: doiTuong } : {}); });
}
// Mật khẩu nằm trong thuộc tính dùng chung matKhau; thiết bị nhận bản mới như nhanVien, lichVaoCua.
function datMatKhau(ma) {
    var ai = ma === 'ADMIN' ? 'quản trị viên' : ma + ' · ' + tenNV(ma);
    var moTa = ma === 'ADMIN' ? 'Dùng trên bàn phím ở cửa và để đăng nhập trang quản trị trên bo. Chưa đặt thì là 123456.'
        : 'Nhân viên dùng mật khẩu này để mở cửa và chấm công trên trang Wi-Fi của bo.';
    return hoi('Đặt mật khẩu cho ' + ai, moTa, async function (mk) {
        var ds = chinhQuy(D.matKhau || {});
        ds[ma] = mk;
        try { await luuCauHinh('matKhau', ds); } catch (e) { throw new Error('Không lưu được mật khẩu.'); }
    }, 'Mật khẩu mới');
}
function coMatKhau(ma) { return !!(D.matKhau || {})[ma]; }
// sinhTrac do thiết bị gửi: {"NV1": {"mat": 5, "vanTay": 1}}; vanTay là số ô, false là chưa có, null là không thấy cảm biến
function sinhTrac(ma) { return ((D.sinhTrac || {})[ma]) || {}; }
function oMat(ma) { var n = sinhTrac(ma).mat; return D.sinhTrac === undefined ? ['Chưa rõ', 'canh'] : n > 0 ? ['Đã có', 'tot'] : ['Chưa có', 'xau']; }
function oVanTay(ma) {
    var v = sinhTrac(ma).vanTay;
    if (D.sinhTrac === undefined || v === undefined) { return ['Chưa rõ', 'canh']; }
    return v === null ? ['Không thấy cảm biến', 'canh'] : v === false ? ['Chưa có', 'xau'] : ['Đã có (ô ' + v + ')', 'tot'];
}

// --- điều khiển cửa ---

function dungDieuKhien() {
    var the = el('div', { class: 'the' }), tb = el('p', { class: 'bao', role: 'status' });
    async function lam(tieuDe, moTa, lenh, xongRoi) { if (await hoiVaGui(tieuDe, moTa, lenh)) { bao(tb, xongRoi, 'tot'); } }
    var mo = nut('Mở cửa từ xa', 'chinh', function () { lam('Mở cửa từ xa', 'Cửa tự đóng lại sau vài giây.', 'moCua', 'Đã mở cửa.'); });
    var dong = nut('Khóa cửa', '', function () { lam('Khóa cửa', 'Đóng cửa ngay.', 'khoaCua', 'Đã khóa cửa.'); });
    var mk = nut('Mở khóa thiết bị, tắt còi', 'do', function () { lam('Mở khóa thiết bị', 'Tắt còi, đặt lại số lần sai và cho phép chấm công lại.', 'moKhoaThietBi', 'Đã mở khóa thiết bị.'); });
    var banPhim = nut('Đổi mật khẩu quản trị', '', async function () { if (await datMatKhau('ADMIN')) { bao(tb, 'Đã lưu mật khẩu quản trị, thiết bị sẽ nhận trong giây lát.', 'tot'); } });
    goc.append(el('h3', { text: 'Trạng thái cửa' }), the, el('div', { class: 'hang' }, [mo, dong, mk, banPhim]), tb);
    function o(ten, gia, lop) { return el('div', { class: 'o ' + (lop || '') }, [el('span', { text: ten }), el('b', { text: gia })]); }
    capNhat = function () {
        var on = trucTuyen(), khoa = D.khoaThietBi === true || D.khoaThietBi === 'true';
        the.replaceChildren(
            o('Thiết bị', on ? 'Trực tuyến' : 'Mất kết nối', on ? 'tot' : 'xau'),
            o('Cửa', !D.cua ? 'Chưa rõ' : D.cua === 'mo' ? 'ĐANG MỞ' : 'ĐÓNG', D.cua === 'mo' ? 'canh' : ''),
            o('Khóa do sai', khoa ? 'ĐANG KHÓA' : 'Không', khoa ? 'xau' : ''),
            o('Số lần sai', (D.soLanSai || 0) + ' / ' + ((D.cauHinh || {}).soLanSaiToiDa || 3), +D.soLanSai ? 'canh' : ''),
            o('Mật khẩu quản trị', coMatKhau('ADMIN') ? 'Đã đặt' : 'Mặc định', coMatKhau('ADMIN') ? '' : 'canh'));
        mo.disabled = dong.disabled = !on || khoa;
        mk.disabled = !on || !khoa;
    };
}

// --- nhân viên ---

function dungNhanVien() {
    var bangO = el('div'), tb = el('p', { class: 'bao', role: 'status' }), cho = null, cu = '';
    var m = oNhap('Mã', { maxlength: 8, size: 7, placeholder: 'NV04', required: true }), t = oNhap('Họ tên', { maxlength: 40, placeholder: 'Họ tên nhân viên', required: true });
    var form = el('form', { class: 'hang', style: 'align-items:flex-end;margin-bottom:12px' }, [m.nhan, t.nhan, el('button', { type: 'submit', class: 'chinh', text: 'Thêm nhân viên' })]);
    form.addEventListener('submit', async function (e) {
        e.preventDefault();
        var moi = m.o.value.trim().toUpperCase(), ten = t.o.value.trim(), ds = chinhQuy(D.nhanVien || {});
        if (!/^[A-Z0-9]{2,8}$/.test(moi) || moi === 'ADMIN') { bao(tb, 'Mã gồm 2 đến 8 chữ cái không dấu hoặc số.', 'xau'); return; }
        if (!ten) { bao(tb, 'Hãy nhập họ tên.', 'xau'); return; }
        if (ds[moi] !== undefined) { bao(tb, 'Mã ' + moi + ' đã có.', 'xau'); return; }
        ds[moi] = ten;
        try { await luuCauHinh('nhanVien', ds); form.reset(); bao(tb, 'Đã thêm ' + ten + '. Tiếp theo hãy đăng ký khuôn mặt hoặc vân tay.', 'tot'); }
        catch (loi) { bao(tb, 'Không lưu được danh sách nhân viên.', 'xau'); }
    });
    async function dangKy(ma, lenh, loai) {
        if (await hoiVaGui('Đăng ký ' + loai, ma + ' · ' + tenNV(ma) + ' đứng tại cửa và làm theo hướng dẫn trên LCD.', lenh, ma)) {
            cho = { ma: ma, stt: +D.stt || 0, loai: loai };
            bao(tb, 'Thiết bị đang chờ ' + tenNV(ma) + ' đăng ký ' + loai + '…', 'canh');
        }
    }
    async function xoa(ma) {
        if (!await hoiVaGui('Xóa nhân viên', 'Xóa khuôn mặt, vân tay và mật khẩu của ' + ma + ' · ' + tenNV(ma) + '. Không hoàn tác được. Lịch sử chấm công vẫn giữ.', 'xoaNhanVien', ma)) { return; }
        var ds = chinhQuy(D.nhanVien || {}), lich = chinhQuy(D.lichVaoCua || {}), gio = chinhQuy(D.gioLam || {}), mk = chinhQuy(D.matKhau || {});
        delete ds[ma];
        try {
            // Bỏ mật khẩu trước, vì thiết bị từ chối matKhau có mã không còn trong nhanVien.
            if (mk[ma]) { delete mk[ma]; await luuCauHinh('matKhau', mk); }
            await luuCauHinh('nhanVien', ds);
            if ((lich.rieng || {})[ma]) { delete lich.rieng[ma]; lich.phienBan = (lich.phienBan || 0) + 1; await luuCauHinh('lichVaoCua', lich); }
            if ((gio.rieng || {})[ma]) { delete gio.rieng[ma]; await luuCauHinh('gioLam', gio); }
            bao(tb, 'Đã xóa ' + ma + '.', 'tot');
        } catch (loi) { bao(tb, 'Thiết bị đã xóa dữ liệu nhưng chưa cập nhật được danh sách.', 'xau'); }
    }
    goc.append(el('h3', { text: 'Nhân viên' }), form, bangO, tb);
    capNhat = function () {
        if (cho && +D.stt > cho.stt && D.suKien === 'dang_ky' && D.maNV === cho.ma) {
            var dat = D.ketQua === 'thanh_cong';
            bao(tb, (dat ? 'Đã đăng ký ' : 'Chưa đăng ký được ') + cho.loai + ' cho ' + tenNV(cho.ma) + '.', dat ? 'tot' : 'xau');
            cho = null;
        }
        var moi = JSON.stringify([D.nhanVien, D.matKhau, D.sinhTrac, trucTuyen()]);
        if (moi === cu) { return; }
        cu = moi;
        bangO.replaceChildren(bang(['Mã', 'Họ tên', 'Khuôn mặt', 'Vân tay', 'Mật khẩu', 'Thao tác'], maNV().map(function (ma) {
            var lenh = [
                nut('Khuôn mặt', 'nho', function () { dangKy(ma, 'dangKyKhuonMat', 'khuôn mặt'); }),
                nut('Vân tay', 'nho', function () { dangKy(ma, 'dangKyVanTay', 'vân tay'); }),
                nut('Xóa', 'nho do', function () { xoa(ma); })];
            lenh.forEach(function (b) { b.disabled = !trucTuyen(); });
            // Đặt mật khẩu chỉ sửa thuộc tính trên ThingsBoard nên làm được cả khi thiết bị mất kết nối.
            lenh.splice(2, 0, nut(coMatKhau(ma) ? 'Đổi mật khẩu' : 'Đặt mật khẩu', 'nho', async function () { if (await datMatKhau(ma)) { bao(tb, 'Đã lưu mật khẩu cho ' + ma + '.', 'tot'); } }));
            return [ma, tenNV(ma), nhan(oMat(ma)), nhan(oVanTay(ma)), nhan(coMatKhau(ma) ? ['Đã đặt', 'tot'] : ['Chưa đặt', 'xau']), el('div', { class: 'hang' }, lenh)];
        }), 'Chưa có nhân viên nào.'));
    };
}

// --- lịch vào cửa và giờ làm ---

function dungLich() {
    var chonO = el('div'), than = el('div'), dongBo = el('span', { class: 'nhan' }), tb = el('p', { class: 'bao', role: 'status' });
    var nguoi = '', khung = [], rieng = false, dsCu = '', daSua = false;
    goc.append(el('div', { class: 'hang dau' }, [el('h3', { text: 'Lịch vào công ty và giờ làm' }), dongBo]), chonO, than, tb);

    function veKhung(k, i) {
        var tu = oNhap('Từ', { type: 'time', value: k.tu, required: true }), den = oNhap('Đến', { type: 'time', value: k.den, required: true });
        tu.o.onchange = function () { k.tu = tu.o.value; daSua = true; };
        den.o.onchange = function () { k.den = den.o.value; daSua = true; };
        return el('div', { class: 'khung' }, [
            el('div', { class: 'hang ngay', role: 'group', 'aria-label': 'Ngày trong tuần' }, NGAY.map(function (n, j) {
                var b = nut(n, '', function () {
                    var v = k.ngay.indexOf(j + 1);
                    if (v < 0) { k.ngay.push(j + 1); k.ngay.sort(); } else { k.ngay.splice(v, 1); }
                    b.setAttribute('aria-pressed', v < 0);
                    daSua = true;
                });
                b.setAttribute('aria-pressed', k.ngay.indexOf(j + 1) >= 0);
                return b;
            })),
            el('div', { class: 'hang', style: 'margin-top:8px;align-items:flex-end' }, [tu.nhan, den.nhan, khung.length > 1 && nut('Bỏ khung này', 'nho do', function () { khung.splice(i, 1); daSua = true; ve(); })])]);
    }
    function ve() {
        var gioChung = D.gioLam || { vao: '08:00', ra: '17:00', treToiDa: 5 }, gio = (gioChung.rieng || {})[nguoi] || gioChung;
        var vao = oNhap('Giờ vào', { type: 'time', value: gio.vao, required: true }), ra = oNhap('Giờ ra', { type: 'time', value: gio.ra, required: true });
        var tre = oNhap('Cho trễ (phút)', { type: 'number', min: 0, max: 120, value: gio.treToiDa, style: 'width:110px', required: true });
        [vao, ra, tre].forEach(function (x) { x.o.addEventListener('change', function () { daSua = true; }); });
        var dungRieng = el('input', { type: 'checkbox', checked: rieng });
        dungRieng.onchange = function () { rieng = dungRieng.checked; daSua = true; ve(); };
        var phan = [
            el('fieldset', {}, [el('legend', { text: 'Được vào công ty' })].concat(khung.map(veKhung), [el('div', { style: 'margin-top:10px' }, [nut('Thêm khung giờ', 'nho', function () { khung.push({ ngay: [], tu: '08:00', den: '17:00' }); daSua = true; ve(); })])])),
            el('fieldset', {}, [el('legend', { text: 'Giờ làm chuẩn' }), el('div', { class: 'hang', style: 'align-items:flex-end' }, [vao.nhan, ra.nhan, tre.nhan])])];
        than.replaceChildren.apply(than, [
            nguoi && el('label', { class: 'ngang', style: 'margin:0 0 12px' }, [dungRieng, 'Dùng lịch và giờ làm riêng cho người này'])
        ].concat(nguoi && !rieng ? [el('p', { class: 'phu', style: 'margin-bottom:12px', text: 'Đang theo lịch chung của công ty.' })] : phan,
            [nut('Lưu và gửi xuống thiết bị', 'chinh', function () { luu(vao.o, ra.o, tre.o); })]).filter(Boolean));
    }
    function mo(ai) {
        nguoi = ai;
        var lich = D.lichVaoCua || {}, r = (lich.rieng || {})[ai];
        rieng = !!ai && (!!r || !!((D.gioLam || {}).rieng || {})[ai]);
        khung = chinhQuy(r || lich.macDinh || [{ ngay: [1, 2, 3, 4, 5], tu: '07:30', den: '18:00' }]);
        daSua = false;
        bao(tb);
        ve();
    }
    async function luu(vao, ra, tre) {
        var theo = !nguoi || rieng;
        if (theo) {
            if (khung.some(function (k) { return !k.ngay.length; })) { bao(tb, 'Mỗi khung giờ phải có ít nhất một ngày.', 'xau'); return; }
            if (khung.some(function (k) { return !k.tu || !k.den || k.tu >= k.den; })) { bao(tb, 'Giờ bắt đầu phải trước giờ kết thúc.', 'xau'); return; }
            if (!vao.value || !ra.value || vao.value >= ra.value) { bao(tb, 'Giờ vào phải trước giờ ra.', 'xau'); return; }
            if (!/^\d+$/.test(tre.value)) { bao(tb, 'Số phút cho trễ phải là số không âm.', 'xau'); return; }
        }
        var lich = Object.assign({ rieng: {} }, chinhQuy(D.lichVaoCua || {})), gio = Object.assign({ rieng: {} }, chinhQuy(D.gioLam || {}));
        var g = theo && { vao: vao.value, ra: ra.value, treToiDa: +tre.value };
        if (!nguoi) { lich.macDinh = khung; Object.assign(gio, g); }
        else if (rieng) { lich.rieng[nguoi] = khung; gio.rieng[nguoi] = g; }
        else { delete lich.rieng[nguoi]; delete gio.rieng[nguoi]; }
        lich.phienBan = (lich.phienBan || 0) + 1;
        try {
            await luuCauHinh('gioLam', gio);
            await luuCauHinh('lichVaoCua', lich);
            daSua = false;
            bao(tb, 'Đã lưu lịch phiên bản ' + lich.phienBan + '.', 'tot');
        } catch (loi) { bao(tb, 'Không lưu được lịch.', 'xau'); }
    }
    capNhat = function () {
        var pb = (D.lichVaoCua || {}).phienBan, khop = pb !== undefined && +D.phienBanLich === +pb;
        dongBo.className = 'nhan ' + (D.loiCauHinh ? 'xau' : khop ? 'tot' : 'canh');
        dongBo.textContent = D.loiCauHinh ? 'Thiết bị báo lỗi: ' + D.loiCauHinh : khop ? 'Thiết bị đã nhận lịch phiên bản ' + pb : 'Đang chờ thiết bị nhận lịch';
        var moi = JSON.stringify([D.nhanVien, D.lichVaoCua, D.gioLam]);
        if (moi === dsCu || (daSua && dsCu)) { return; }
        dsCu = moi;
        if (nguoi && !(D.nhanVien || {})[nguoi]) { nguoi = ''; }
        var c = oChon('Áp dụng cho', [['', 'Cả công ty (mặc định)']].concat(dsNhanVien()), nguoi);
        c.o.onchange = function () { mo(c.o.value); };
        chonO.replaceChildren(el('div', { style: 'margin-bottom:12px' }, [c.nhan]));
        var giu = tb.textContent, lop = tb.className;
        mo(nguoi);
        tb.textContent = giu;
        tb.className = lop;
    };
}

// --- cấu hình thiết bị (thuộc tính cauHinh) ---

// [khóa, nhãn, mặc định, nhỏ nhất, lớn nhất, bước, giải thích]. Khoảng lấy đúng như firmware (api/thingsboard_api.md mục 3).
var CAU_HINH = [
    ['tuKhoaSau', 'Cửa tự đóng sau (giây)', 5, 1, 60, 1, 'Cửa mở bao lâu thì tự đóng.'],
    ['soLanSaiToiDa', 'Số lần sai tối đa', 3, 1, 10, 1, 'Sai liên tiếp bao nhiêu lần thì khóa thiết bị và kêu còi.'],
    ['nguongMat', 'Ngưỡng khuôn mặt', 0.5, 0.3, 0.95, 0.05, 'Cao hơn: khó nhận nhầm người nhưng dễ không nhận ra.'],
    ['denTatSau', 'Đèn tắt sau (giây)', 30, 5, 3600, 1, 'Hết người bao lâu thì tắt đèn.'],
    ['pirKetSau', 'PIR kẹt sau (giây)', 120, 10, 3600, 1, 'PIR báo có người liên tục bao lâu thì coi là kẹt.']];

function dungCauHinh() {
    var than = el('div'), dongBo = el('span', { class: 'nhan' }), tb = el('p', { class: 'bao', role: 'status' });
    var o = {}, cu = '', daSua = false;
    goc.append(el('div', { class: 'hang dau' }, [el('h3', { text: 'Cấu hình thiết bị' }), dongBo]), than, tb);
    function ve() {
        var ch = D.cauHinh || {};
        than.replaceChildren.apply(than, [el('div', { class: 'hang', style: 'align-items:flex-start' }, CAU_HINH.map(function (c) {
            var gia = ch[c[0]] !== undefined ? ch[c[0]] : c[2];
            var x = oNhap(c[1], { type: 'number', min: c[3], max: c[4], step: c[5], value: gia, required: true, style: 'width:120px', title: c[6] });
            x.o.addEventListener('input', function () { daSua = true; });
            o[c[0]] = x.o;
            x.nhan.append(el('span', { class: 'phu', text: c[3] + ' – ' + c[4] + (ch[c[0]] === undefined ? ', mặc định' : '') }));
            return x.nhan;
        })), el('div', { class: 'hang', style: 'margin-top:10px' }, [
            nut('Lưu và gửi xuống thiết bị', 'chinh', luu),
            nut('Về mặc định', 'nho', function () { CAU_HINH.forEach(function (c) { o[c[0]].value = c[2]; }); daSua = true; bao(tb, 'Đã điền giá trị mặc định, bấm Lưu để gửi.', 'canh'); })])]);
    }
    async function luu() {
        var moi = Object.assign({}, chinhQuy(D.cauHinh || {}));
        for (var i = 0; i < CAU_HINH.length; i++) {
            var c = CAU_HINH[i], v = o[c[0]].value.trim().replace(',', '.'), n = +v;
            if (v === '' || isNaN(n) || n < c[3] || n > c[4] || (c[5] === 1 && n % 1)) {
                bao(tb, c[1] + ' phải là ' + (c[5] === 1 ? 'số nguyên ' : 'số ') + 'từ ' + c[3] + ' đến ' + c[4] + '.', 'xau');
                o[c[0]].focus();
                return;
            }
            moi[c[0]] = n;
        }
        try {
            await luuCauHinh('cauHinh', moi);
            daSua = false;
            bao(tb, trucTuyen() ? 'Đã lưu. Thiết bị áp dụng ngay.' : 'Đã lưu. Thiết bị đang ngoại tuyến, sẽ nhận khi kết nối lại.', 'tot');
        } catch (loi) { bao(tb, 'Không lưu được cấu hình.', 'xau'); }
    }
    capNhat = function () {
        dongBo.className = 'nhan ' + (D.loiCauHinh ? 'xau' : trucTuyen() ? 'tot' : 'canh');
        dongBo.textContent = D.loiCauHinh ? 'Thiết bị báo lỗi: ' + D.loiCauHinh : trucTuyen() ? 'Thiết bị trực tuyến' : 'Thiết bị ngoại tuyến';
        var moi = JSON.stringify(D.cauHinh || {});
        if (moi === cu || daSua) { return; }
        cu = moi;
        ve();
    };
}

// --- khoảng ngày dùng chung cho lịch sử và chuyên cần ---

function khoangNgay(truoc, tai) {
    var homNay = luc(Date.now()).ngay;
    var tu = oNhap('Từ ngày', { type: 'date', value: congNgay(homNay, -truoc), max: homNay }), den = oNhap('Đến ngày', { type: 'date', value: homNay, max: homNay });
    tu.o.onchange = den.o.onchange = function () { if (tu.o.value && den.o.value) { tai(); } };
    return { o: [tu.nhan, den.nhan], tu: function () { return tu.o.value; }, den: function () { return den.o.value; } };
}
function tuTaiLai(tai) {
    var sttCu, dsCu;
    return function () {
        var ds = JSON.stringify([D.nhanVien, D.gioLam]);
        if (D.stt !== sttCu || ds !== dsCu) { sttCu = D.stt; dsCu = ds; tai(); }
    };
}

// --- lịch sử ---

function dungLichSu() {
    var bangO = el('div'), tb = el('p', { class: 'bao', role: 'status' }), locO = el('div', { class: 'hang', style: 'align-items:flex-end;margin-bottom:12px' });
    var ds = [], lan = 0, ngay = khoangNgay(7, tai);
    var ai = oChon('Nhân viên', [['', 'Tất cả']]), kq = oChon('Kết quả', [['', 'Tất cả']].concat(Object.keys(KET_QUA).map(function (k) { return [k, KET_QUA[k][0]]; })));
    ai.o.onchange = kq.o.onchange = ve;
    var xuat = nut('Xuất CSV', '', function () {
        taiCSV('lich_su_' + ngay.tu() + '_' + ngay.den() + '.csv', ['STT', 'Ngày', 'Giờ', 'Sự kiện', 'Mã NV', 'Họ tên', 'Phương thức', 'Kết quả', 'Giờ công'], loc().map(function (s) {
            var l = luc(s.ts);
            return [s.stt, l.ngay, l.giay, SU_KIEN[s.suKien] || s.suKien, s.maNV, tenNV(s.maNV), PHUONG_THUC[s.phuongThuc] || s.phuongThuc, (KET_QUA[s.ketQua] || [s.ketQua])[0], (GIO_CONG[s.gioCong] || [''])[0]];
        }));
    });
    locO.append.apply(locO, ngay.o.concat([ai.nhan, kq.nhan]));
    goc.append(el('div', { class: 'hang dau' }, [el('h3', { text: 'Lịch sử' }), xuat]), locO, bangO, tb);
    function loc() { return ds.filter(function (s) { return (!ai.o.value || s.maNV === ai.o.value) && (!kq.o.value || s.ketQua === kq.o.value); }); }
    function ve() {
        var hien = loc();
        xuat.disabled = !hien.length;
        bangO.replaceChildren(bang(['Thời gian', 'Sự kiện', 'Nhân viên', 'Phương thức', 'Kết quả', 'Giờ công'], hien.slice(0, 200).map(function (s) {
            var l = luc(s.ts), g = GIO_CONG[s.gioCong] || ['', ''];
            return [ngayViet(l.ngay) + ' ' + l.giay, SU_KIEN[s.suKien] || s.suKien, s.maNV ? s.maNV + ' · ' + tenNV(s.maNV) : 'Không rõ', PHUONG_THUC[s.phuongThuc] || s.phuongThuc, nhan(KET_QUA[s.ketQua] || [s.ketQua, '']), g[0] ? nhan(g) : ''];
        }), 'Không có sự kiện nào trong khoảng này.'));
        bao(tb, ds.length >= GIOI_HAN ? 'Chỉ lấy được ' + GIOI_HAN + ' sự kiện mới nhất, hãy chọn khoảng ngày ngắn hơn.' : hien.length > 200 ? 'Hiện 200 trên ' + hien.length + ' dòng. File CSV có đủ.' : hien.length ? hien.length + ' dòng' : '', ds.length >= GIOI_HAN ? 'canh' : 'phu');
    }
    async function tai() {
        var n = ++lan, giu = ai.o.value;
        ai.o.replaceChildren.apply(ai.o, [['', 'Tất cả'], ['ADMIN', 'Quản trị viên']].concat(dsNhanVien()).map(function (d) { return el('option', { value: d[0], text: d[1] }); }));
        ai.o.value = giu;
        try {
            var moi = await laySuKien(dauNgay(ngay.tu()), dauNgay(congNgay(ngay.den(), 1)) - 1);
            if (n === lan) { ds = moi; ve(); }
        } catch (loi) { if (n === lan) { bao(tb, 'Không tải được lịch sử.', 'xau'); } }
    }
    capNhat = tuTaiLai(tai);
}

// --- chuyên cần ---

function dungChuyenCan() {
    var bangO = el('div'), the = el('div', { class: 'the' }), tb = el('p', { class: 'bao', role: 'status' }), ds = [], lan = 0;
    var ngay = khoangNgay(7, tai), xem = oChon('Xem theo', [['ngay', 'Từng ngày'], ['tuan', 'Tổng theo tuần']]);
    xem.o.onchange = ve;
    var xuat = nut('Xuất CSV', '', function () { var b = duLieu(); taiCSV('chuyen_can_' + ngay.tu() + '_' + ngay.den() + '.csv', b.cot, b.hang.map(function (h) { return h.map(function (o) { return Array.isArray(o) ? o[0] : o; }); })); });
    goc.append(el('div', { class: 'hang dau' }, [el('h3', { text: 'Chuyên cần' }), xuat]), the, el('div', { class: 'hang', style: 'align-items:flex-end;margin-bottom:12px' }, ngay.o.concat([xem.nhan])), bangO, tb);

    // Mỗi người mỗi ngày: lượt đầu tính đi muộn, lượt cuối tính về sớm.
    function theoNgay() {
        var nhom = {};
        ds.forEach(function (s) {
            if (s.suKien !== 'xac_thuc' || s.ketQua !== 'thanh_cong' || CHAM_CONG.indexOf(s.phuongThuc) < 0) { return; }
            var k = luc(s.ts).ngay + '|' + s.maNV;
            (nhom[k] = nhom[k] || []).push(s);
        });
        return Object.keys(nhom).sort(function (a, b) { var x = a.split('|'), y = b.split('|'); return x[0] === y[0] ? (x[1] < y[1] ? -1 : 1) : (x[0] < y[0] ? 1 : -1); }).map(function (k) {
            var l = nhom[k].sort(function (a, b) { return a.ts - b.ts; }), p = k.split('|'), dau = l[0], cuoi = l.length > 1 ? l[l.length - 1] : null;
            var gc = D.gioLam || {}, g = (gc.rieng || {})[p[1]] || gc, vao = luc(dau.ts).gio;
            return { ngay: p[0], ma: p[1], vao: vao, ra: cuoi ? luc(cuoi.ts).gio : '', lech: g.vao ? phut(vao) - phut(g.vao) : null, muon: dau.gioCong === 'di_muon', som: !!cuoi && cuoi.gioCong === 've_som' };
        });
    }
    function soVoi(d) { return d.lech === null ? '' : d.lech > 0 ? 'Muộn ' + d.lech + ' phút' : d.lech < 0 ? 'Sớm ' + -d.lech + ' phút' : 'Đúng giờ vào'; }
    function ketLuan(d) { return d.muon && d.som ? ['Đi muộn, về sớm', 'xau'] : d.muon ? ['Đi muộn', 'canh'] : d.som ? ['Về sớm', 'canh'] : ['Đúng giờ', 'tot']; }
    function duLieu() {
        var l = theoNgay();
        if (xem.o.value === 'ngay') {
            return { cot: ['Ngày', 'Mã', 'Họ tên', 'Giờ vào', 'So với giờ làm', 'Giờ ra', 'Kết luận'], hang: l.map(function (d) { return [ngayViet(d.ngay), d.ma, tenNV(d.ma), d.vao, soVoi(d), d.ra || 'Chưa có', ketLuan(d)]; }) };
        }
        var nhom = {};
        l.forEach(function (d) {
            var t2 = congNgay(d.ngay, -thu(d.ngay)), k = t2 + '|' + d.ma, n = nhom[k] = nhom[k] || { t2: t2, ma: d.ma, so: 0, muon: 0, som: 0 };
            n.so++; n.muon += d.muon; n.som += d.som;
        });
        return { cot: ['Tuần từ', 'Mã', 'Họ tên', 'Số ngày đi làm', 'Số lần đi muộn', 'Số lần về sớm'], hang: Object.keys(nhom).sort(function (a, b) { return a.slice(0, 10) === b.slice(0, 10) ? (a < b ? -1 : 1) : (a < b ? 1 : -1); }).map(function (k) { var n = nhom[k]; return [ngayViet(n.t2), n.ma, tenNV(n.ma), n.so, n.muon, n.som]; }) };
    }
    function ve() {
        var l = theoNgay(), b = duLieu(), homNay = luc(Date.now()).ngay, nay = l.filter(function (d) { return d.ngay === homNay; });
        function o(ten, so, lop) { return el('div', { class: 'o ' + (so && lop || '') }, [el('span', { text: ten }), el('b', { text: so })]); }
        the.replaceChildren(
            o('Đã đến hôm nay', nay.length + ' / ' + maNV().length), o('Đi muộn hôm nay', nay.filter(function (d) { return d.muon; }).length, 'canh'),
            o('Đi muộn cả kỳ', l.filter(function (d) { return d.muon; }).length, 'canh'), o('Về sớm cả kỳ', l.filter(function (d) { return d.som; }).length, 'canh'));
        xuat.disabled = !b.hang.length;
        bangO.replaceChildren(bang(b.cot, b.hang.map(function (h) { return h.map(function (x) { return Array.isArray(x) ? nhan(x) : x; }); }), 'Chưa có lượt chấm công nào trong khoảng này.'));
        bao(tb, ds.length >= GIOI_HAN ? 'Khoảng ngày quá dài, số liệu có thể thiếu. Hãy chọn ngắn hơn.' : '', ds.length >= GIOI_HAN ? 'canh' : '');
    }
    async function tai() {
        var n = ++lan;
        try {
            var moi = await laySuKien(dauNgay(ngay.tu()), dauNgay(congNgay(ngay.den(), 1)) - 1);
            if (n === lan) { ds = moi; ve(); }
        } catch (loi) { if (n === lan) { bao(tb, 'Không tải được dữ liệu chuyên cần.', 'xau'); } }
    }
    capNhat = tuTaiLai(tai);
}

// --- vòng đời widget ---

self.onInit = function () {
    goc = el('div', { class: 'cc' });
    self.ctx.$container.append(goc);
    var che = { dieu_khien: dungDieuKhien, nhan_vien: dungNhanVien, lich: dungLich, cau_hinh: dungCauHinh, lich_su: dungLichSu, chuyen_can: dungChuyenCan }[self.ctx.settings.cheDo];
    if (!che) { goc.append(el('p', { text: 'Chưa chọn phần hiển thị (settings.cheDo).' })); return; }
    che();
    self.onDataUpdated();
};

self.onDataUpdated = function () {
    if (!capNhat) { return; }
    self.ctx.defaultSubscription.data.forEach(function (d) {
        var v = d.data.length ? d.data[d.data.length - 1][1] : undefined;
        if (typeof v === 'string' && v[0] === '{') { try { v = JSON.parse(v); } catch (e) { v = undefined; } }
        D[d.dataKey.name] = v === '' && d.dataKey.name !== 'loiCauHinh' ? undefined : v;
    });
    if (self.ctx.datasources && self.ctx.datasources[0] && (self.ctx.datasources[0].entityId || self.ctx.datasources[0].entity)) { capNhat(); }
};

self.typeParameters = function () {
    return { maxDatasources: 1, maxDataKeys: -1, singleEntity: true, previewWidth: '100%', previewHeight: '100%' };
};

self.onDestroy = function () {
    if (goc) { goc.remove(); }
};
