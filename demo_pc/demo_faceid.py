"""Trang demo FaceID: hiển thị camera của bo ESP32-S3 và gửi lệnh đăng ký, xóa khuôn mặt qua cáp USB.

Chạy:  python demo_faceid.py [--port COM6] [--no-browser]
"""
import argparse
import json
import queue
import struct
import threading
import time
import webbrowser
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import serial
from serial.tools import list_ports

BAUD = 2_000_000
HTTP_PORT = 8765
MAGIC = b"\xAA\x55\xF0\x0F"
MAX_PAYLOAD = 100_000
NAME_BYTES = 31
USB_VENDORS = (0x1A86, 0x303A, 0x10C4)  # CH343, Espressif, CP210x
HOSTS = {f"127.0.0.1:{HTTP_PORT}", f"localhost:{HTTP_PORT}"}


class Board:
    """Keeps the serial link to the board alive and shares its frames and events with the web page."""

    def __init__(self, port):
        self.wanted_port = port
        self.ser = None
        self.write_lock = threading.Lock()
        self.frame = None
        self.frame_id = 0
        self.frame_ready = threading.Condition()
        self.listeners = set()
        self.listeners_lock = threading.Lock()
        self.sticky = {"link": {"t": "link", "state": "searching"}}
        threading.Thread(target=self._run, daemon=True).start()

    def subscribe(self):
        q = queue.Queue(maxsize=200)
        with self.listeners_lock:
            for event in self.sticky.values():
                q.put(event)
            self.listeners.add(q)
        return q

    def unsubscribe(self, q):
        with self.listeners_lock:
            self.listeners.discard(q)

    def publish(self, event):
        with self.listeners_lock:
            if event["t"] in ("link", "people", "io"):
                self.sticky[event["t"]] = event
            for q in self.listeners:
                try:
                    q.put_nowait(event)
                except queue.Full:
                    pass

    def send(self, op, name=""):
        ser = self.ser
        if not ser:
            return False
        try:
            with self.write_lock:
                ser.write(f"{op} {name}\n".encode() if name else f"{op}\n".encode())
            return True
        except serial.SerialException:
            return False

    def _find_port(self):
        if self.wanted_port:
            return self.wanted_port
        for p in list_ports.comports():
            if p.vid in USB_VENDORS:
                return p.device
        return None

    def _set_link(self, state, port=None):
        if self.sticky["link"].get("state") != state:
            self.publish({"t": "link", "state": state, "port": port})

    def _run(self):
        while True:
            port = self._find_port()
            if not port:
                self._set_link("searching")
                time.sleep(1)
                continue
            try:
                ser = serial.Serial()
                ser.port, ser.baudrate, ser.timeout = port, BAUD, 0.2
                ser.dtr = ser.rts = False  # these lines drive reset and BOOT on the board
                ser.open()
                ser.set_buffer_size(rx_size=1 << 18)
            except (serial.SerialException, OSError):
                self._set_link("busy", port)
                time.sleep(1.5)
                continue
            self.ser = ser
            try:
                self._read(ser, port)
            except (serial.SerialException, OSError):
                pass
            finally:
                self.ser = None
                ser.close()
                self._set_link("searching")

    def _read(self, ser, port):
        buf = bytearray()
        last_packet = time.monotonic()
        connected = False
        while True:
            buf += ser.read(max(1, ser.in_waiting))
            for kind, payload in self._packets(buf):
                last_packet = time.monotonic()
                if not connected:
                    connected = True
                    self._set_link("connected", port)
                    self.send("L")
                self._dispatch(kind, payload)
            if time.monotonic() - last_packet > 4:
                connected = False
                self._set_link("silent", port)

    @staticmethod
    def _packets(buf):
        """Yields complete packets and removes them, skipping anything that is not a valid packet."""
        while True:
            start = buf.find(MAGIC)
            if start < 0:
                del buf[:-3]
                return
            del buf[:start]
            if len(buf) < 9:
                return
            kind, size = struct.unpack_from("<BI", buf, 4)
            if size > MAX_PAYLOAD:
                del buf[:4]
                continue
            if len(buf) < 13 + size:
                return
            payload = bytes(buf[9:9 + size])
            (crc,) = struct.unpack_from("<I", buf, 9 + size)
            if zlib.crc32(payload) != crc:
                del buf[:4]
                continue
            del buf[:13 + size]
            yield chr(kind), payload

    def _dispatch(self, kind, payload):
        if kind == "J":
            with self.frame_ready:
                self.frame = payload
                self.frame_id += 1
                self.frame_ready.notify_all()
        elif kind == "S":
            try:
                self.publish(json.loads(payload))
            except ValueError:
                pass


def clean_name(name):
    """Fits a name into the board's fixed-size field without cutting a Vietnamese character in half."""
    name = "".join(c for c in str(name) if c.isprintable() and c not in '"\\').strip()
    return name.encode()[:NAME_BYTES].decode(errors="ignore").strip()


class Handler(BaseHTTPRequestHandler):
    board: Board = None
    page = Path(__file__).with_name("index.html")

    def log_message(self, *args):
        pass

    def _allowed(self):
        # Blocks other websites open in the same browser from reading the camera or sending commands.
        if self.headers.get("Host") in HOSTS:
            return True
        self.send_error(403)
        return False

    def _reply(self, code, body, kind="application/json"):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if not self._allowed():
            return
        try:
            if self.path == "/":
                self._reply(200, self.page.read_bytes(), "text/html; charset=utf-8")
            elif self.path == "/pir":
                self._reply(200, self.page.with_name("pir.html").read_bytes(), "text/html; charset=utf-8")
            elif self.path.partition("?")[0] == "/stream":
                self._stream()
            elif self.path == "/events":
                self._events()
            else:
                self.send_error(404)
        except (ConnectionError, TimeoutError):
            pass

    def do_POST(self):
        if not self._allowed():
            return
        if self.path != "/cmd" or self.headers.get("Content-Type") != "application/json":
            self.send_error(400)
            return
        try:
            data = json.loads(self.rfile.read(min(int(self.headers.get("Content-Length", 0)), 1000)))
            op, name = data["op"], clean_name(data.get("name", ""))
        except (ValueError, KeyError, TypeError):
            self.send_error(400)
            return
        if op not in ("E", "X", "C", "L", "R", "Q", "O", "P") or (op in ("E", "X") and not name) or (op == "P" and name not in ("0", "1")):
            self._reply(400, json.dumps({"ok": False}).encode())
            return
        ok = self.board.send(op, name)
        self._reply(200 if ok else 503, json.dumps({"ok": ok, "name": name}).encode())

    def _stream(self):
        self.send_response(200)
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        seen = -1
        while True:
            with self.board.frame_ready:
                self.board.frame_ready.wait_for(lambda: self.board.frame_id != seen and self.board.frame)
                seen, frame = self.board.frame_id, self.board.frame
            self.wfile.write(b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n" % len(frame) + frame + b"\r\n")

    def _events(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        q = self.board.subscribe()
        try:
            while True:
                try:
                    text = f"data: {json.dumps(q.get(timeout=10), ensure_ascii=False)}\n\n"
                except queue.Empty:
                    text = ": ping\n\n"
                self.wfile.write(text.encode())
                self.wfile.flush()
        finally:
            self.board.unsubscribe(q)


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = False  # on Windows, reuse would let two copies of the demo share the port


def main():
    parser = argparse.ArgumentParser(description="Demo FaceID ESP32-S3")
    parser.add_argument("--port", help="cổng COM của bo, ví dụ COM6; bỏ trống để tự tìm")
    parser.add_argument("--no-browser", action="store_true", help="không tự mở trình duyệt")
    args = parser.parse_args()

    url = f"http://127.0.0.1:{HTTP_PORT}/"
    try:
        server = Server(("127.0.0.1", HTTP_PORT), Handler)
    except OSError:
        print(f"Demo đang chạy sẵn rồi, hãy mở {url}")
        return
    Handler.board = Board(args.port)
    print(f"Demo FaceID đang chạy tại {url}\nĐóng cửa sổ này hoặc bấm Ctrl+C để dừng.")
    if not args.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
