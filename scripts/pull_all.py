#!/usr/bin/env python3
import base64
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import uart_exec as ue

OUT_DIR = os.environ.get("NX3_DUMP_DIR", os.path.join(os.getcwd(), "nx3_dump"))
os.makedirs(OUT_DIR, exist_ok=True)

def save_text(fd, name, cmd, timeout=30.0):
    print(f"[TEXT] {name} ...", flush=True)
    out, ok = ue.run_single(fd, cmd, timeout=timeout)
    path = os.path.join(OUT_DIR, name)
    with open(path, "w") as f:
        f.write(out + "\n")
    print(f"       -> {len(out)} chars (ok={ok})", flush=True)
    return ok

def save_b64(fd, name, cmd, timeout=180.0):
    print(f"[BIN ] {name} ...", flush=True)
    path = os.path.join(OUT_DIR, name)
    ok, n = ue.run_raw_b64(fd, cmd, path, timeout=timeout)
    print(f"       -> {n} bytes (ok={ok})", flush=True)
    return ok

fd = ue.open_serial()
try:
    # Recover cleanly in case shell is at '>' prompt
    ue.write_all(fd, b"\x03\r")
    time.sleep(0.3)
    if not ue.ensure_login(fd):
        print("LOGIN_FAILED", file=sys.stderr)
        sys.exit(2)

    # 1. Core binary / compressed artifacts
    save_b64(fd, "config.gz", "cat /proc/config.gz", 120)
    save_b64(fd, "meson-sm1-x96-air-4g-gbit.dtb.gz", "gzip -c /boot/dtb/amlogic/meson-sm1-x96-air-4g-gbit.dtb", 120)
    save_b64(fd, "live_dt.dts.gz", "dtc -q -I fs -O dts /sys/firmware/devicetree/base 2>/dev/null | gzip -c", 120)
    save_b64(fd, "emmc_autoscript", "cat /boot/emmc_autoscript", 60)
    save_b64(fd, "emmc_autoscript_rst", "cat /boot/emmc_autoscript_rst", 60)
    save_b64(fd, "uboot_env_64k.bin.gz", "dd if=/dev/mmcblk2 bs=65536 skip=19776 count=1 status=none | gzip -c", 60)

    # 2. Check /boot/dtb/amlogic/*.dtb and eMMC reserved/env/dtb layout + small hardware text dumps
    save_text(fd, "ophub_release.txt", "cat /etc/ophub-release /etc/armbian-release /etc/issue 2>&1; ls -la /usr/share/openvfd/conf/ 2>&1")
    save_b64(fd, "dmesg.txt.gz", "dmesg | gzip -c", 90)
    save_b64(fd, "debugfs_dump.txt.gz", "(for f in /sys/kernel/debug/gpio /sys/kernel/debug/pwm /sys/kernel/debug/clk/clk_summary /sys/kernel/debug/regulator/regulator_summary /sys/kernel/debug/meson-clk-msr/measure_summary /sys/kernel/debug/pinctrl/*/pins /sys/kernel/debug/pinctrl/*/pinmux-pins /sys/kernel/debug/pinctrl/*/pinconf-pins /sys/kernel/debug/mmc0/ios /sys/kernel/debug/mmc2/ios /sys/kernel/debug/devices_deferred /sys/kernel/debug/pm_genpd/pm_genpd_summary; do [ -r \"$f\" ] && echo \"===== $f =====\" && cat \"$f\" 2>/dev/null; done) | gzip -c", 180)
    save_text(fd, "gpioinfo.txt", "gpioinfo 2>&1")
    save_text(fd, "ethtool.txt", "ethtool eth0 2>&1; ethtool -i eth0 2>&1; ethtool -m eth0 2>&1")
    save_text(fd, "mmc_info.txt", "for f in /sys/block/mmcblk2/device/*; do [ -f \"$f\" ] && echo \"$(basename $f): $(cat \"$f\" 2>/dev/null | tr '\\n' ' ')\"; done; echo '---SDIO---'; for f in /sys/bus/mmc/devices/mmc0:0001/*; do [ -f \"$f\" ] && echo \"$(basename $f): $(cat \"$f\" 2>/dev/null | tr '\\n' ' ')\"; done")
    save_text(fd, "sound_and_misc.txt", "aplay -l 2>&1; arecord -l 2>&1; rfkill list 2>&1; iw list 2>&1 | head -n 40; ls -la /dev/i2c* /dev/spi* /dev/video* /dev/media* /dev/dri* /dev/lirc* 2>&1")
    save_text(fd, "emmc_gap_scan.txt", "python3 -c 'import struct; f=open(\"/dev/mmcblk2\",\"rb\"); [print(f\"{m:4d}MB: {b[:16].hex()} {b[:16]!r}\") for m in range(0,1608,4) for b in [((f.seek(m*1048576),f.read(64))[1])] if any(b) and (m<72 or m>=580)]' | head -n 120", 60)
finally:
    os.close(fd)
print("ALL_DONE")
