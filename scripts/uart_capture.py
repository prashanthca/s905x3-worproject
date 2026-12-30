#!/usr/bin/env python3
import os
import select
import signal
import sys
import termios
import time

PORT = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyUSB0"
BAUD = int(sys.argv[2]) if len(sys.argv) > 2 else 115200
LOG_PATH = sys.argv[3] if len(sys.argv) > 3 else "uart_capture.log"
IDLE_AFTER_DATA = float(sys.argv[4]) if len(sys.argv) > 4 else 25.0
MAX_WAIT = float(sys.argv[5]) if len(sys.argv) > 5 else 300.0

BAUD_MAP = {
    9600: termios.B9600,
    19200: termios.B19200,
    38400: termios.B38400,
    57600: termios.B57600,
    115200: termios.B115200,
    230400: termios.B230400,
    460800: termios.B460800,
    921600: termios.B921600,
    1500000: termios.B1500000,
}

stop_requested = False

def handle_signal(signum, frame):
    global stop_requested
    stop_requested = True

signal.signal(signal.SIGINT, handle_signal)
signal.signal(signal.SIGTERM, handle_signal)

fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
# Raw mode, 8N1, no flow control
attrs[0] = 0  # iflag
attrs[1] = 0  # oflag
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL  # cflag
attrs[3] = 0  # lflag
speed = BAUD_MAP[BAUD]
attrs[4] = speed  # ispeed
attrs[5] = speed  # ospeed
attrs[6][termios.VMIN] = 1
attrs[6][termios.VTIME] = 0
termios.tcsetattr(fd, termios.TCSANOW, attrs)
termios.tcflush(fd, termios.TCIFLUSH)

start = time.monotonic()
last_rx = None
total_bytes = 0

print(f"LISTENING on {PORT} at {BAUD} 8N1 -> {LOG_PATH}", flush=True)

with open(LOG_PATH, "wb") as logf:
    try:
        while not stop_requested:
            now = time.monotonic()
            if now - start > MAX_WAIT:
                print(f"\n[STOP] max wait ({MAX_WAIT}s) reached, total_bytes={total_bytes}", flush=True)
                break
            if last_rx is not None and (now - last_rx) >= IDLE_AFTER_DATA:
                print(f"\n[STOP] idle for {IDLE_AFTER_DATA}s after data, total_bytes={total_bytes}", flush=True)
                break

            rlist, _, _ = select.select([fd], [], [], 0.5)
            if rlist:
                try:
                    data = os.read(fd, 4096)
                except BlockingIOError:
                    continue
                if not data:
                    continue
                last_rx = time.monotonic()
                total_bytes += len(data)
                logf.write(data)
                logf.flush()
                sys.stdout.write(data.decode("utf-8", errors="replace"))
                sys.stdout.flush()
    finally:
        os.close(fd)
        print(f"\n[DONE] captured {total_bytes} bytes to {LOG_PATH}", flush=True)
