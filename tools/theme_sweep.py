"""Cycle every meter style/theme over one USB session and print render fps and errors.
Opening the port resets the board, so everything runs on a single connection."""
import json,time,re
from serial_link import open_device
port=open_device()
def drain(seconds):
    end=time.time()+seconds;buf=b''
    while time.time()<end:buf+=port.read(65536)
    return buf.decode(errors='replace')
print(re.findall(r'render [\d.]+ fps',drain(12))[-1:] or 'boot')
cases=[(0,a,0) for a in range(11)]+[(1,0,d) for d in range(4)]+[(2,c<<8,0) for c in range(2)]
for screen in (0,1):
    for style,analog,digital in cases:
        port.write(('SETTINGS '+json.dumps({'screen':screen,'style':style,'analog_theme':analog,'digital_theme':digital})+'\n').encode())
        out=drain(11)
        fps=re.findall(r'render ([\d.]+) fps',out)
        bad=[l for l in out.splitlines() if re.search(r'Guru|abort|panic|assert|NO_MEM|E \(',l)]
        print(f'screen={screen} style={style} analog={analog} digital={digital} fps={fps[-1:] } errors={bad[:2]}',flush=True)
port.close()
