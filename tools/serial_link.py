"""USB Serial/JTAG connection that preserves control lines and disables hangup resets."""
import glob
import os
import termios
import serial

class NoResetSerial(serial.Serial):
    # Serial.open normally toggles DTR and then RTS separately, which can reset P4.
    def _update_dtr_state(self):
        pass

    def _update_rts_state(self):
        pass

    def open(self):
        super().open()
        attributes = termios.tcgetattr(self.fileno())
        attributes[2] &= ~termios.HUPCL
        termios.tcsetattr(self.fileno(), termios.TCSANOW, attributes)

def device_path():
    # The usbmodem number changes with the Mac USB port; UV_PORT overrides.
    if os.environ.get('UV_PORT'):
        return os.environ['UV_PORT']
    ports = sorted(glob.glob('/dev/cu.usbmodem*'))
    if not ports:
        raise SystemExit('Board not found: no /dev/cu.usbmodem* (check the USB cable)')
    return ports[0]

def open_device():
    return NoResetSerial(device_path(),115200,timeout=.2)
