"""Capture the board screen (1/4 scale) over USB: python tools/screenshot.py out.png
Sends CONTROL SCREENSHOT and decodes the "SHOT" lines (RGB565 hex) into a PNG."""
import sys, time, zlib, struct
from serial_link import open_device
out = sys.argv[1] if len(sys.argv) > 1 else 'screenshot.png'
p = open_device()
p.read(65536)
p.write(b'CONTROL SCREENSHOT\n'); p.flush()
end = time.time() + 30; buf = b''
while time.time() < end and b'SHOT_END' not in buf:
    buf += p.read(65536)
p.close()
rows = {}; w = h = 0
for line in buf.decode(errors='replace').splitlines():
    if line.startswith('SHOT_BEGIN'):
        _, w, h = line.split(); w, h = int(w), int(h)
    elif line.startswith('SHOT '):
        parts = line.split()
        if len(parts) == 3: rows[int(parts[1])] = parts[2]
if not w: raise SystemExit('no screenshot received')
raw = b''
for y in range(h):
    hexrow = rows.get(y, '')
    px = [int(hexrow[i:i+4], 16) for i in range(0, len(hexrow) - 3, 4)][:w]
    px += [0] * (w - len(px))
    raw += b'\x00' + b''.join(bytes((((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)) for v in px)
def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')
open(out, 'wb').write(png)
print(f'{out}: {w}x{h}, {len(rows)} rows')
