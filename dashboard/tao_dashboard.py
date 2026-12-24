"""Tạo các file JSON để nhập vào ThingsBoard: widget chấm công và hai dashboard (Quản trị, Chuyên cần).
Nhân viên mở cửa bằng trang Wi-Fi trên bo nên không còn dashboard Mở cửa.

Chạy lại sau khi sửa file trong thư mục widget:  python tao_dashboard.py
"""
import json
import uuid
from pathlib import Path

GOC = Path(__file__).resolve().parent
TEN_THIET_BI = "cua-cham-cong-1"
FQN = "cham_cong"
ALIAS = str(uuid.uuid5(uuid.NAMESPACE_URL, "cham-cong/thiet-bi"))

KHOA = [("timeseries", k) for k in ("cua", "khoaThietBi", "soLanSai", "stt", "suKien", "maNV", "ketQua")] + [
    ("attribute", k) for k in ("active", "nhanVien", "lichVaoCua", "gioLam", "cauHinh", "matKhau", "phienBanLich", "loiCauHinh", "sinhTrac")]


def nguon(khoa):
    return {"type": "entity", "name": None, "entityAliasId": ALIAS, "filterId": None, "dataKeys": [
        {"name": k, "type": loai, "label": k, "color": "#2196f3", "settings": {}, "_hash": round(0.01 * (i + 1), 2)} for i, (loai, k) in enumerate(khoa)]}


def cau_hinh(tieu_de, them):
    return {"showTitle": False, "title": tieu_de, "backgroundColor": "#ffffff", "color": "rgba(0, 0, 0, 0.87)", "padding": "12px", "dropShadow": True,
            "enableFullscreen": True, "enableDataExport": False, "borderRadius": "10px", "widgetStyle": {}, "widgetCss": "", "titleStyle": {"fontSize": "16px", "fontWeight": 500},
            "showTitleIcon": False, "useDashboardTimewindow": False, "showLegend": False, "actions": {}, "noDataDisplayMessage": "", **them}


def cham_cong(che_do, tieu_de):
    return {"typeFullFqn": f"tenant.{FQN}", "type": "latest", "config": cau_hinh(tieu_de, {
        "datasources": [nguon(KHOA)], "settings": {"cheDo": che_do},
        "timewindow": {"realtime": {"timewindowMs": 60000}}})}


def bang_canh_bao(tieu_de, loai, sua):
    cot = [("createdTime", "Thời gian"), ("type", "Cảnh báo"), ("severity", "Mức"), ("status", "Trạng thái")]
    return {"typeFullFqn": "system.alarm_widgets.alarms_table", "type": "alarm", "config": cau_hinh(tieu_de, {
        "showTitle": True, "displayTimewindow": True, "datasources": [], "alarmsPollingInterval": 5, "alarmsMaxCountLoad": 0, "alarmsFetchSize": 100, "pageSize": 1024,
        "timewindow": {"selectedTab": 0, "realtime": {"realtimeType": 0, "timewindowMs": 2592000000}},
        "settings": {"enableSelection": sua, "enableSearch": True, "displayDetails": True, "allowAcknowledgment": sua, "allowClear": sua, "allowAssign": False, "displayActivity": False,
                     "displayPagination": True, "defaultPageSize": 10, "defaultSortOrder": "-createdTime", "enableSelectColumnDisplay": False, "enableStickyAction": False, "enableFilter": True, "alarmsTitle": tieu_de},
        "alarmSource": {"type": "entity", "name": "alarms", "entityAliasId": ALIAS, "filterId": None, "dataKeys": [
            {"name": k, "type": "alarm", "label": ten, "color": "#2196f3", "settings": {}, "_hash": round(0.1 * (i + 1), 2)} for i, (k, ten) in enumerate(cot)]},
        "alarmFilterConfig": {"statusList": [], "severityList": [], "typeList": loai, "searchPropagatedAlarms": False}})}


def dashboard(ten, o, gon=False):
    """o: danh sách (widget, cột, hàng, rộng, cao, cao trên điện thoại)."""
    widget, cho = {}, {}
    for i, (w, cot, hang, rong, cao, cao_dt) in enumerate(o):
        ma = str(uuid.uuid5(uuid.NAMESPACE_URL, f"cham-cong/{ten}/{i}"))
        widget[ma] = {"id": ma, "sizeX": rong, "sizeY": cao, "row": 0, "col": 0, **w}
        cho[ma] = {"sizeX": rong, "sizeY": cao, "row": hang, "col": cot, "mobileOrder": i, "mobileHeight": cao_dt}
    return {"title": ten, "name": ten, "image": None, "mobileHide": False, "mobileOrder": None, "configuration": {
        "description": "Đề tài chấm công ESP32-S3", "widgets": widget, "filters": {},
        "entityAliases": {ALIAS: {"id": ALIAS, "alias": "Thiết bị cửa", "filter": {"type": "entityName", "resolveMultiple": False, "entityType": "DEVICE", "entityNameFilter": TEN_THIET_BI}}},
        "states": {"default": {"name": ten, "root": True, "layouts": {"main": {"widgets": cho, "gridSettings": {
            "backgroundColor": "#eef1f5", "color": "rgba(0,0,0,0.87)", "columns": 24, "margin": 12, "outerMargin": True, "backgroundSizeMode": "100%",
            "autoFillHeight": False, "mobileAutoFillHeight": False, "mobileRowHeight": 70, "layoutType": "default"}}}}},
        "timewindow": {"selectedTab": 0, "realtime": {"interval": 1000, "timewindowMs": 60000}, "aggregation": {"type": "NONE", "limit": 25000}},
        "settings": {"stateControllerId": "entity", "showTitle": True, "showDashboardsSelect": False, "showEntitiesSelect": False, "showFilters": False,
                     "showDashboardTimewindow": False, "showDashboardExport": False, "showUpdateDashboardImage": False, "toolbarAlwaysOpen": True, "hideToolbar": gon}}}


def main():
    doc = lambda ten: (GOC / "widget" / ten).read_text(encoding="utf-8")
    mac_dinh = cau_hinh("Chấm công", {"datasources": [], "settings": {"cheDo": "dieu_khien"}, "timewindow": {"realtime": {"timewindowMs": 60000}}})
    ket_qua = {
        "widget_cham_cong.json": {"fqn": FQN, "name": "Chấm công", "deprecated": False, "image": None, "description": "Điều khiển cửa, nhân viên, mật khẩu, lịch, cấu hình thiết bị, lịch sử và chuyên cần.", "tags": [],
                                  "descriptor": {"type": "latest", "sizeX": 10, "sizeY": 6, "resources": [], "templateHtml": "", "templateCss": doc("cham_cong.css"), "controllerScript": doc("cham_cong.js"),
                                                 "settingsForm": [], "dataKeySettingsForm": [], "defaultConfig": json.dumps(mac_dinh, ensure_ascii=False)}},
        "dashboard_quan_tri.json": dashboard("Chấm công - Quản trị", [
            (cham_cong("dieu_khien", "Trạng thái cửa"), 0, 0, 10, 5, 4), (cham_cong("nhan_vien", "Nhân viên"), 10, 0, 14, 8, 8), (cham_cong("lich", "Lịch và giờ làm"), 0, 5, 10, 13, 9),
            (cham_cong("lich_su", "Lịch sử"), 10, 8, 14, 10, 8), (cham_cong("cau_hinh", "Cấu hình thiết bị"), 0, 18, 10, 7, 7), (bang_canh_bao("Cảnh báo", [], True), 10, 18, 14, 7, 6)]),
        "dashboard_chuyen_can.json": dashboard("Chấm công - Chuyên cần", [
            (cham_cong("chuyen_can", "Chuyên cần"), 0, 0, 24, 11, 9), (cham_cong("lich_su", "Lịch sử"), 0, 11, 14, 10, 8), (bang_canh_bao("Cảnh báo đi muộn", ["Nhân viên đi muộn"], False), 14, 11, 10, 10, 6)]),
    }
    for ten, nd in ket_qua.items():
        (GOC / ten).write_text(json.dumps(nd, ensure_ascii=False, indent=2), encoding="utf-8")
        print("Đã tạo", ten)


if __name__ == "__main__":
    main()
