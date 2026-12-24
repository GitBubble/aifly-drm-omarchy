#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Pre-warmed Hi3403 Dual-Core SVP_NNN NPU Agent PTY Bridge Server.

Spawns /opt/orangepi-aifly-1b/app/run_aifly_agent.sh inside a host PTY (without
modifying any files in /opt/orangepi-aifly-1b), waits until the 1.25 GiB EAGLE
.om models finish loading into MMZ ("You>"), buffers the real startup banner,
and bridges the live PTY over /run/hi3403-npu-agent.sock into Omarchy's native
org.omarchy.agent Wayland terminal window when clicked from QuickShell's Dock.
"""
from __future__ import annotations

import argparse
import fcntl
import os
import pty
import select
import signal
import socket
import struct
import subprocess
import sys
import termios
import threading
import time
from pathlib import Path


def set_winsize(fd: int, rows: int, cols: int) -> None:
    try:
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
    except OSError:
        pass


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--sock", default="/run/omarchy-bridge/hi3403-npu-agent.sock")
    ap.add_argument("--ready-file", default="/run/omarchy-bridge/hi3403-npu-agent.ready")
    ap.add_argument("--max-seconds", type=float, default=0.0, help="Auto-shutdown cleanly after N seconds (0 = unlimited)")
    ap.add_argument(
        "--runner",
        default="/opt/orangepi-aifly-1b/app/run_aifly_agent.sh",
    )
    args = ap.parse_args()
    t_deadline = (time.monotonic() + args.max_seconds) if args.max_seconds > 0 else 0.0

    sock_path = Path(args.sock)
    ready_path = Path(args.ready_file)
    sock_path.unlink(missing_ok=True)
    ready_path.unlink(missing_ok=True)

    master_fd, slave_fd = pty.openpty()
    set_winsize(master_fd, 30, 82)

    env = os.environ.copy()
    env["TERM"] = "xterm-256color"
    env["COLORTERM"] = "truecolor"

    proc = subprocess.Popen(
        [args.runner, "--max-new-tokens", "180"],
        stdin=slave_fd,
        stdout=slave_fd,
        stderr=slave_fd,
        close_fds=True,
        env=env,
        start_new_session=True,
    )
    os.close(slave_fd)

    banner_buf = bytearray()
    clients: list[socket.socket] = []
    clients_lock = threading.Lock()
    prompt_ready_evt = threading.Event()
    triggered = False
    stop_flag = False

    def auto_feed_prompts() -> None:
        """Once Omarchy's org.omarchy.agent window attaches, type two live
        prompts synchronized strictly to the PTY 'You>' readiness prompt."""
        time.sleep(1.0)
        prompts = [
            "查看当前开发板的温度、CPU 负载与 MMZ 内存整体状态。",
            "用纯 C 写一个极简 svp_aclInit 初始化 main 函数示例。",
        ]
        for idx, text in enumerate(prompts):
            if idx > 0:
                if not prompt_ready_evt.wait(timeout=18.0):
                    return
                time.sleep(0.25)
                prompt_ready_evt.clear()
                os.write(master_fd, b"/mode b1\n")
                prompt_ready_evt.wait(timeout=3.0)
                time.sleep(0.25)
            prompt_ready_evt.clear()
            for ch in text:
                if stop_flag:
                    return
                os.write(master_fd, ch.encode("utf-8"))
                time.sleep(0.026)
            time.sleep(0.15)
            os.write(master_fd, b"\n")

    def pty_reader() -> None:
        nonlocal stop_flag
        ready_marked = False
        while not stop_flag:
            r, _, _ = select.select([master_fd], [], [], 0.2)
            if not r:
                if proc.poll() is not None:
                    break
                continue
            try:
                data = os.read(master_fd, 4096)
            except OSError:
                break
            if not data:
                break

            with clients_lock:
                if not clients:
                    banner_buf.extend(data)
                    if len(banner_buf) > 65536:
                        del banner_buf[:-65536]
                else:
                    dead = []
                    for c in clients:
                        try:
                            c.sendall(data)
                        except OSError:
                            dead.append(c)
                    for d in dead:
                        clients.remove(d)

            if not ready_marked and b"You>" in banner_buf:
                ready_marked = True
                ready_path.write_text("ready\n", encoding="utf-8")
            if b"You>" in data:
                prompt_ready_evt.set()

    t_read = threading.Thread(target=pty_reader, daemon=True)
    t_read.start()

    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(str(sock_path))
    os.chmod(str(sock_path), 0o666)
    srv.listen(4)
    srv.settimeout(0.5)

    def handle_sig(signum, _frame):
        nonlocal stop_flag
        stop_flag = True

    signal.signal(signal.SIGTERM, handle_sig)
    signal.signal(signal.SIGINT, handle_sig)

    try:
        while not stop_flag and proc.poll() is None:
            if t_deadline > 0.0 and time.monotonic() >= t_deadline:
                stop_flag = True
                break
            try:
                conn, _ = srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break

            with clients_lock:
                if banner_buf:
                    try:
                        conn.sendall(bytes(banner_buf))
                    except OSError:
                        conn.close()
                        continue
                clients.append(conn)
                if not triggered:
                    triggered = True
                    threading.Thread(target=auto_feed_prompts, daemon=True).start()

            def client_pump(c: socket.socket) -> None:
                try:
                    while not stop_flag:
                        chunk = c.recv(1024)
                        if not chunk:
                            break
                        # Optional resize packet: \x00RSZ<rows_u16><cols_u16>
                        if len(chunk) == 8 and chunk[:4] == b"\x00RSZ":
                            rows, cols = struct.unpack("HH", chunk[4:8])
                            set_winsize(master_fd, rows, cols)
                            continue
                        os.write(master_fd, chunk)
                except OSError:
                    pass
                finally:
                    with clients_lock:
                        if c in clients:
                            clients.remove(c)
                    try:
                        c.close()
                    except OSError:
                        pass

            threading.Thread(target=client_pump, args=(conn,), daemon=True).start()
    finally:
        stop_flag = True
        try:
            os.write(master_fd, b"/quit\n")
            proc.wait(timeout=4)
        except Exception:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except Exception:
                pass
        try:
            srv.close()
        except Exception:
            pass
        sock_path.unlink(missing_ok=True)
        ready_path.unlink(missing_ok=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
