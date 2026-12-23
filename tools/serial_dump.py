# -*- coding: utf-8 -*-
"""抓 Cardputer 的 USB CDC 日志：打开端口 -> 读 N 秒 -> 关闭。
注意：只置 DTR（告诉芯片主机在线），绝不要拉 RTS，否则芯片会被按在复位里。
用法: python tools/serial_dump.py [COM6] [秒数]
"""
import sys, time
import serial

port = sys.argv[1] if len(sys.argv) > 1 else "COM6"
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0

s = serial.Serial()
s.port = port
s.baudrate = 115200
s.timeout = 0.2
s.dtr = True
s.rts = False
s.open()
t0 = time.time()
try:
    while time.time() - t0 < secs:
        line = s.readline()
        if line:
            sys.stdout.write(line.decode("utf-8", "replace"))
finally:
    s.close()
print("\n[CLOSED] %.1fs" % (time.time() - t0))
