#!/usr/bin/env python3
import getpass
import os
import select
import sys
import termios
import time

PORT = "/dev/ttyUSB0"
BAUD = termios.B115200

def open_serial(port=PORT):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0
    attrs[1] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[3] = 0
    attrs[4] = BAUD
    attrs[5] = BAUD
    attrs[6][termios.VMIN] = 1
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    termios.tcflush(fd, termios.TCIFLUSH)
    return fd

def drain(fd, secs=0.3):
    deadline = time.monotonic() + secs
    buf = b""
    while time.monotonic() < deadline:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            try:
                c = os.read(fd, 8192)
                if c:
                    buf += c
            except BlockingIOError:
                pass
    return buf

def read_until(fd, patterns, timeout=15.0):
    buf = b""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        rem = max(0.05, min(0.5, deadline - time.monotonic()))
        r, _, _ = select.select([fd], [], [], rem)
        if r:
            try:
                chunk = os.read(fd, 8192)
            except BlockingIOError:
                continue
            if chunk:
                buf += chunk
                for p in patterns:
                    if p in buf:
                        return buf, p
    return buf, None

def write_all(fd, data, chunk=32, delay=0.004):
    view = memoryview(data)
    for i in range(0, len(view), chunk):
        sent = 0
        sub = view[i:i+chunk]
        while sent < len(sub):
            try:
                n = os.write(fd, sub[sent:])
                sent += n
            except BlockingIOError:
                select.select([], [fd], [], 0.1)
        if delay:
            time.sleep(delay)

def ensure_login(fd, user="root", password=None):
    drain(fd, 0.4)
    write_all(fd, b"\r")
    buf, pat = read_until(fd, [b"login:", b"# ", b"Password:"], timeout=4.0)
    if pat == b"# ":
        return True
    if pat is None:
        write_all(fd, b"\r")
        _, pat = read_until(fd, [b"login:", b"# ", b"Password:"], timeout=4.0)
        if pat == b"# ":
            return True
    if pat == b"login:":
        write_all(fd, (user + "\r").encode())
        _, pat = read_until(fd, [b"Password:", b"# "], timeout=8.0)
        if pat == b"# ":
            return True
    if pat == b"Password:":
        if password is None:
            password = os.environ.get("NX3_ROOT_PASSWORD")
        if password is None:
            password = getpass.getpass(f"{user} password: ")
        write_all(fd, (password + "\r").encode())
        _, pat = read_until(fd, [b"# ", b"Login incorrect"], timeout=12.0)
        if pat == b"# ":
            return True
    return False

def run_single(fd, cmd, timeout=30.0):
    drain(fd, 0.2)
    tag = str(int(time.monotonic() * 1000))
    # Split marker in shell so echoed input never matches output!
    marker_out = f"__MK{tag}__:".encode()
    line = f"{cmd}; echo __MK\"\"{tag}__:$?\r"
    write_all(fd, line.encode())
    buf, pat = read_until(fd, [marker_out], timeout=timeout)
    if pat:
        tail, _ = read_until(fd, [b"\n"], timeout=2.0)
        buf += tail
    text = buf.decode("utf-8", errors="replace").replace("\r\n", "\n").replace("\r", "")
    # Strip echoed first line and trailing marker
    idx = text.find(marker_out.decode())
    if idx != -1:
        text = text[:idx]
    # Trim up to first newline (echoed command)
    nl = text.find("\n")
    if nl != -1 and ("__MK" in text[:nl] or cmd[:15] in text[:nl]):
        text = text[nl+1:]
    return text.rstrip(), pat is not None

def run_raw_b64(fd, cmd, out_path, timeout=180.0):
    drain(fd, 0.2)
    tag = str(int(time.monotonic() * 1000))
    beg = f"__B64START{tag}__".encode()
    end = f"__B64END{tag}__".encode()
    line = f"echo __B64START\"\"{tag}__; ({cmd}) | base64 -w 76; echo __B64END\"\"{tag}__\r"
    write_all(fd, line.encode())
    buf, pat = read_until(fd, [end], timeout=timeout)
    if not pat:
        return False, len(buf)
    sidx = buf.find(beg)
    eidx = buf.find(end)
    if sidx == -1 or eidx == -1:
        return False, len(buf)
    payload = buf[sidx + len(beg):eidx]
    import base64
    raw = base64.b64decode(b"".join(payload.split()))
    with open(out_path, "wb") as f:
        f.write(raw)
    return True, len(raw)

def main():
    mode = sys.argv[1]
    fd = open_serial()
    try:
        if not ensure_login(fd):
            print("LOGIN_FAILED", file=sys.stderr)
            sys.exit(2)
        if mode == "cmd":
            cmd = sys.argv[2]
            timeout = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
            out, ok = run_single(fd, cmd, timeout=timeout)
            print(out)
            if not ok:
                print("\n[WARN] timed out waiting for marker", file=sys.stderr)
                sys.exit(3)
        elif mode == "b64":
            cmd = sys.argv[2]
            out_path = sys.argv[3]
            timeout = float(sys.argv[4]) if len(sys.argv) > 4 else 180.0
            ok, n = run_raw_b64(fd, cmd, out_path, timeout=timeout)
            print(f"OK={ok} BYTES={n} PATH={out_path}")
            if not ok:
                sys.exit(3)
        elif mode == "batch":
            # Read commands separated by lines from stdin
            timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 30.0
            for raw_line in sys.stdin:
                cmd = raw_line.strip()
                if not cmd or cmd.startswith("#"):
                    continue
                print(f"\n===== CMD: {cmd} =====")
                out, ok = run_single(fd, cmd, timeout=timeout)
                print(out)
                if not ok:
                    print("[WARN] timed out", file=sys.stderr)
    finally:
        os.close(fd)

if __name__ == "__main__":
    main()
