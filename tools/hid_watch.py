"""直接读取 Windows 侧收到的 HID 输入报告，用来判断设备到底有没有把报告发上来"""
import sys
import time

import hid

KEYBOARD_MATCH = b"70af09def289"


def find_path(usage_page, usage):
    for d in hid.enumerate(0, 0):
        path = d["path"]
        if KEYBOARD_MATCH in path.lower() and d["usage_page"] == usage_page and d["usage"] == usage:
            return path
    return None


def main(seconds=15):
    path = find_path(1, 6)
    if path is None:
        print("keyboard interface not found")
        return 1
    print("watching", path)
    dev = hid.device()
    dev.open_path(path)
    dev.set_nonblocking(1)
    t0 = time.time()
    while time.time() - t0 < seconds:
        r = dev.read(64)
        if r:
            print(f"{time.time() - t0:6.2f}s  report: {bytes(r).hex(' ')}", flush=True)
        else:
            time.sleep(0.02)
    dev.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(int(sys.argv[1]) if len(sys.argv) > 1 else 15))
