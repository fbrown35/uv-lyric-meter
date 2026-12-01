"""Store the private Google Calendar iCal URL in device NVS without echoing it.
Put "google_ical_url" in .secrets.json (Google Calendar > Settings > the calendar >
"Secret address in iCal format"), then run: python tools/provision_calendar.py
Use --clear to remove the stored URL from the device.
"""
import argparse, json, pathlib, time
from serial_link import open_device
parser = argparse.ArgumentParser()
parser.add_argument('--clear', action='store_true')
args = parser.parse_args()
url = ''
if not args.clear:
    root = pathlib.Path(__file__).resolve().parent.parent
    try:
        url = json.loads((root / '.secrets.json').read_text()).get('google_ical_url')
        if not isinstance(url, str) or not url.startswith('https://') or len(url) >= 512 \
                or any(c in url for c in ' \r\n\t'):
            raise ValueError
    except Exception:
        raise SystemExit('google_ical_url is missing or invalid in .secrets.json. Value withheld.')
port = open_device()
port.write(('CALENDAR ' + json.dumps({'ical_url': url}) + '\n').encode()); port.flush()
end = time.time() + 12; pending = b''
while time.time() < end:
    pending += port.read(65536)
    if b'CALENDAR_OK' in pending:
        port.close(); print('Calendar URL ' + ('removed.' if args.clear else 'saved to device NVS. Value withheld.')); break
    if b'CALENDAR_FAILED' in pending:
        port.close(); raise SystemExit('Device rejected the calendar URL. Value withheld.')
    if len(pending) > 131072: pending = pending[-65536:]
else:
    port.close(); raise SystemExit('No acknowledgement. Value withheld.')
