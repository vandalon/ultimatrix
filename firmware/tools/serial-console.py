#!/usr/bin/env python3
"""Send one command to the clock's USB serial console and print the answer (docs/SETTINGS.md, USB console).

Usage: serial-console.py <port> "<command>" [seconds]   e.g. serial-console.py /dev/cu.usbmodem1101 "api GET /api/settings"
Needs pyserial.
"""
import serial, sys, time
port, cmd, wait = sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 8
s = serial.Serial(port, 115200, timeout=0.2)
s.dtr = False; s.rts = False
time.sleep(0.3); s.reset_input_buffer()
s.write((cmd + "\n").encode())
buf = b""; end = time.time() + wait
while time.time() < end:
    buf += s.read(4096)
    if buf.endswith(b"\r\n> ") or buf.endswith(b"\n> "): break
sys.stdout.write(buf.decode("utf-8", "replace"))
