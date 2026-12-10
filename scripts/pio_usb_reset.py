Import("env")
import time
import serial
from serial.tools import list_ports

# Automatically switches XIAO ESP32S3 from TinyUSB Composite (MSC + CDC, 2886:0056)
# into ROM Download Mode (303A:1001) before esptool runs, so `pio run -t upload`
# works hands-free in a single command even while USB Mass Storage is active.

def find_port_by_vid_pid(vid, pid):
    for p in list_ports.comports():
        if p.vid == vid and p.pid == pid:
            return p.device
    return None

def before_upload(source, target, env):
    # If already in Espressif ROM bootloader / HWCDC (303A:1001), use it directly
    rom_port = find_port_by_vid_pid(0x303A, 0x1001)
    if rom_port:
        env.Replace(UPLOAD_PORT=rom_port)
        return

    # Otherwise check for TinyUSB Composite XIAO ESP32S3 (2886:0056)
    tusb_port = find_port_by_vid_pid(0x2886, 0x0056)
    if not tusb_port:
        return

    print(f"[usb-reset] Triggering 1200-baud bootloader reboot on {tusb_port}...")
    try:
        s = serial.Serial(tusb_port, 1200)
        s.dtr = False
        time.sleep(0.1)
        s.close()
    except Exception as e:
        print(f"[usb-reset] Warning: 1200-baud touch raised: {e}")

    # Wait up to 6 seconds for ROM bootloader port (303A:1001) to enumerate
    deadline = time.time() + 6.0
    while time.time() < deadline:
        rom_port = find_port_by_vid_pid(0x303A, 0x1001)
        if rom_port:
            print(f"[usb-reset] Bootloader ready on {rom_port}")
            time.sleep(0.3)
            env.Replace(UPLOAD_PORT=rom_port)
            return
        time.sleep(0.15)

env.AddPreAction("upload", before_upload)
