"""Serial gateway for the STM32F407 DHT11 lab. No synthetic measurements."""
from __future__ import annotations

import argparse
import json
import logging
import math
import queue
import threading
import time
from collections import deque
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import serial

ROOT = Path(__file__).resolve().parent
LOG = logging.getLogger("gateway")


class Gateway:
    def __init__(self, port, baud=115200):
        self.port, self.baud = port, baud
        self.lock = threading.RLock()
        self.stop_event = threading.Event()
        self.commands = queue.Queue(maxsize=1)
        self.history = deque(maxlen=180)
        self.serial = None
        self.last_valid = None
        self.pending_payload = None
        self.expected_time = None
        self.sync_phase = None
        self.deadline = 0
        self.state = dict(connected=False, sensor="waiting", temperature=None,
                          humidity=None, received_at=None, last_line=None,
                          time_sync="idle", time_message="尚未校时", port=port,
                          transport_error=None)

    def start(self):
        self.worker = threading.Thread(target=self._run, daemon=True)
        self.worker.start()

    def stop(self):
        self.stop_event.set()
        if hasattr(self, "worker"):
            self.worker.join(timeout=2)

    def snapshot(self):
        with self.lock:
            result = dict(self.state)
            age = None if self.last_valid is None else time.monotonic() - self.last_valid
            result["freshness"] = "missing" if age is None else "expired" if age > 7 else "fresh"
            result["age_seconds"] = age
            if not result["connected"]:
                result["sensor"] = "disconnected"
            result["history"] = list(self.history)
            return result

    def queue_time_sync(self):
        with self.lock:
            if not self.state["connected"]:
                return 503, "串口未连接"
            if self.state["time_sync"] == "pending":
                return 409, "已有校时请求正在等待设备确认"
            self.state.update(time_sync="pending", time_message="已排队，等待设备 TIME 确认")
            self.commands.put_nowait("sync")
            return 202, "已排队，HTTP 202 不代表校时成功"

    def _fail_sync(self, message):
        with self.lock:
            if self.state["time_sync"] == "pending":
                self.state.update(time_sync="failed", time_message=message)
            self.sync_phase = None
            self.expected_time = None
            self.pending_payload = None
        while True:
            try:
                self.commands.get_nowait()
            except queue.Empty:
                break

    def _send(self, payload):
        sent = self.serial.write(payload)
        if sent != len(payload):
            raise serial.SerialTimeoutException("incomplete serial write")
        self.serial.flush()
        LOG.info("TX %s", payload.hex(" "))

    def _advance_sync(self):
        try:
            command = self.commands.get_nowait()
        except queue.Empty:
            command = None
        if command == "sync":
            self.sync_phase = "probe"
            self.deadline = time.monotonic() + 3
            self._send(b"\xff")
        if self.sync_phase and time.monotonic() > self.deadline:
            self._fail_sync("设备校时确认超时")

    def _parse_line(self, line):
        LOG.info("RX %s", line)
        with self.lock:
            self.state["last_line"] = line[:160]
            parts = line.split(",")
            if parts[0] == "ENV" and len(parts) == 3:
                try:
                    t, h = map(float, parts[1:])
                except ValueError:
                    return
                if not (math.isfinite(t) and math.isfinite(h) and -40 <= t <= 80 and 0 <= h <= 100):
                    return
                now = datetime.now().astimezone().isoformat(timespec="seconds")
                sample = dict(temperature=t, humidity=h, received_at=now)
                self.last_valid = time.monotonic()
                self.state.update(sample, sensor="ok", transport_error=None)
                self.history.append(sample)
            elif parts == ["ERR", "DHT11"]:
                self.state["sensor"] = "error"
            elif parts == ["ERR", "UART"]:
                self.state["transport_error"] = "设备串口接收出错，需重新同步"
                self._fail_sync("设备串口接收出错")
            elif parts == ["ACK", "SYNC"] and self.sync_phase == "probe":
                now = datetime.now().astimezone()
                if not 2000 <= now.year <= 2099:
                    self._fail_sync("电脑年份超出设备支持的 2000—2099")
                    return
                self.expected_time = now.strftime("%Y-%m-%d %H:%M:%S")
                self.pending_payload = bytes((now.year - 2000, now.month, now.day,
                                              now.isoweekday(), now.hour, now.minute, now.second))
                self.sync_phase = "result"
                self.deadline = time.monotonic() + 3
                self._send(self.pending_payload)
            elif parts == ["ACK", "7"]:
                pass  # Assembly acknowledgment is not a successful time update.
            elif parts[0] == "TIME" and self.sync_phase == "result":
                if parts == ["TIME", "OK", self.expected_time]:
                    self.state.update(time_sync="confirmed", time_message="设备已确认：" + self.expected_time)
                    self.sync_phase = None
                elif len(parts) == 3 and parts[1] == "ERR":
                    self.state.update(time_sync="rejected", time_message=parts[2])
                    self.sync_phase = None

    def _run(self):
        while not self.stop_event.is_set():
            buffer = bytearray()
            discarding = False
            try:
                with serial.Serial(self.port, self.baud, timeout=0.1, write_timeout=1) as device:
                    self.serial = device
                    with self.lock:
                        self.state.update(connected=True, sensor="waiting", transport_error=None)
                    LOG.info("Serial connected: %s @ %s", self.port, self.baud)
                    while not self.stop_event.is_set():
                        self._advance_sync()
                        chunk = device.read(max(1, min(device.in_waiting, 256)))
                        for byte in chunk:
                            if byte == 10:
                                if not discarding:
                                    try:
                                        line = buffer.rstrip(b"\r").decode("ascii")
                                    except UnicodeDecodeError:
                                        line = ""
                                    if line:
                                        self._parse_line(line)
                                buffer.clear()
                                discarding = False
                            elif not discarding:
                                buffer.append(byte)
                                if len(buffer) > 256:
                                    buffer.clear()
                                    discarding = True
            except (serial.SerialException, OSError) as exc:
                LOG.warning("Serial disconnected: %s", exc)
                with self.lock:
                    self.state.update(connected=False, transport_error=str(exc))
                self._fail_sync("串口断开，校时未确认")
                self.stop_event.wait(1)
            finally:
                self.serial = None
                with self.lock:
                    self.state["connected"] = False
                self._fail_sync("串口已关闭")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        LOG.debug("HTTP " + fmt, *args)

    def json_response(self, code, data):
        body = json.dumps(data, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/api/state":
            return self.json_response(200, self.server.gateway.snapshot())
        if self.path not in ("/", "/index.html"):
            return self.json_response(404, {"error": "not found"})
        body = (ROOT / "web/index.html").read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/api/time":
            return self.json_response(404, {"error": "not found"})
        code, message = self.server.gateway.queue_time_sync()
        self.json_response(code, {"message": message, "status": "queued"} if code == 202 else {"error": message})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default="COM5")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--http-port", type=int, default=8765)
    args = parser.parse_args()
    (ROOT / "evidence").mkdir(exist_ok=True)
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s",
                        handlers=[logging.FileHandler(ROOT / "evidence/gateway.log", encoding="utf-8"),
                                  logging.StreamHandler()])
    gateway = Gateway(args.port, args.baud)
    server = ThreadingHTTPServer(("0.0.0.0", args.http_port), Handler)
    server.gateway = gateway
    gateway.start()
    LOG.info("Gateway listening on 0.0.0.0:%s, serial %s", args.http_port, args.port)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        gateway.stop()


if __name__ == "__main__":
    main()
