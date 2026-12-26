"""Record a board's serial log to a file.
usage: serial_log.py PORT SECONDS OUTFILE [reset]   ('reset' restarts the board first)
Run with PlatformIO's Python, which has pyserial: ~/.platformio/penv/bin/python"""
import sys, time, serial
port, secs, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 0.2
s.dtr = False; s.rts = False
s.open()
if len(sys.argv) > 4 and sys.argv[4] == 'reset':
    s.rts = True; time.sleep(0.2); s.rts = False
end = time.time() + secs
with open(out, 'wb') as f:
    while time.time() < end:
        try:
            d = s.read(4096)
        except Exception:
            time.sleep(0.5)
            try: s.close(); s.open()
            except Exception: pass
            continue
        if d: f.write(d); f.flush()
