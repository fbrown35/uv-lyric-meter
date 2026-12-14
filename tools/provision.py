"""Send local secrets to device NVS without echoing credentials.
Run with the ESP-IDF Python environment: python tools/provision.py
Needs wifi_ssid plus at least one recognition credential:
  rapidapi_key  RapidAPI Shazam key (free 500/month, used first)
  audd_token    AudD token (paid; fallback only). May be "".
If "rapidapi_key" is present it is stored ("" removes it); if absent it is unchanged.
"""
import json, pathlib, time
from serial_link import open_device
root = pathlib.Path(__file__).resolve().parent.parent
try:
    values = json.loads((root / '.secrets.json').read_text())
    values.setdefault('audd_token', '')
    for key, limit in [('wifi_ssid',32),('wifi_password',64),('audd_token',255)]:
        if not isinstance(values.get(key),str) or len(values[key].encode()) > limit:
            raise ValueError('invalid field')
    fields = ['wifi_ssid','wifi_password','audd_token']
    if 'rapidapi_key' in values:
        key = values['rapidapi_key']
        if not isinstance(key,str) or (key and (len(key) < 16 or len(key) >= 128
                or any(c <= ' ' or c > '~' for c in key))):
            raise ValueError('invalid field')
        fields.append('rapidapi_key')
    if not values['wifi_ssid'] or not (values['audd_token'] or values.get('rapidapi_key')):
        raise ValueError('required field empty')
except Exception:
    raise SystemExit('Private configuration is missing or invalid. Values withheld.')
port = open_device()
port.write(('PROVISION ' + json.dumps({k: values[k] for k in fields},ensure_ascii=True) + '\n').encode()); port.flush()
end=time.time()+12
pending=b''
while time.time()<end:
    pending+=port.read(65536)
    if b'PROVISION_OK' in pending:
        port.close(); print('Credentials saved to device NVS. Values withheld.'); break
    if b'PROVISION_FAILED' in pending:
        port.close(); raise SystemExit('Device rejected provisioning. Values withheld.')
    if len(pending)>131072: pending=pending[-65536:]
else:
    port.close(); raise SystemExit('No provisioning acknowledgement. Values withheld.')
