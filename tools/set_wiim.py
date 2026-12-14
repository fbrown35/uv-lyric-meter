"""Store the WiiM / LinkPlay streamer address in device NVS (not a secret).
Usage: python tools/set_wiim.py 10.0.1.5   |   python tools/set_wiim.py --clear
Tip: reserve the streamer's IP in the router (DHCP reservation) so it does not change."""
import argparse, json, time
from serial_link import open_device
parser = argparse.ArgumentParser()
parser.add_argument('host', nargs='?', default='')
parser.add_argument('--clear', action='store_true')
parser.add_argument('--delay-ms', type=int, help='lyric delay for WiiM tracks, + = later')
args = parser.parse_args()
host = '' if args.clear else args.host
if not args.clear and not host and args.delay_ms is None:
    parser.error('give an IP/hostname, --delay-ms or --clear')
port = open_device()
msg = {}
if host or args.clear: msg['host'] = host
if args.delay_ms is not None: msg['delay_ms'] = args.delay_ms
port.write(('WIIM ' + json.dumps(msg) + '\n').encode()); port.flush()
end = time.time() + 12; pending = b''
while time.time() < end:
    pending += port.read(65536)
    for line in pending.splitlines():
        if b'WIIM_OK' in line or b'WIIM_FAILED' in line:
            print(line[line.find(b'WIIM_'):].decode(errors='replace')); port.close()
            raise SystemExit(0 if b'WIIM_OK' in line else 1)
    if len(pending) > 131072: pending = pending[-65536:]
port.close(); raise SystemExit('No acknowledgement')
