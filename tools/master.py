"""CH340 bench client for the six-register SensorNode (19200 8E1)."""
import argparse
import struct
import sys
import time

STATION = 1
REG_NAMES = ("LED", "ADC", "mV", "temp_C", "RH_pct", "aux")


def crc16(data):
    crc = 0xffff
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


def request(fc, address, value):
    payload = struct.pack(">BBHH", STATION, fc, address, value)
    return payload + struct.pack("<H", crc16(payload))


class ProtocolError(ValueError):
    pass


class SlaveException(ProtocolError):
    def __init__(self, code):
        self.code = code
        super().__init__(f"Modbus exception 0x{code:02X}")


def read_exact(port, count):
    data = port.read(count)
    if len(data) != count:
        raise ProtocolError(f"response timeout: expected {count} bytes, received {len(data)}")
    return data


class Master:
    def __init__(self, port, trace=print):
        self.port = port
        self.trace = trace

    def exchange(self, fc, address, value):
        packet = request(fc, address, value)
        time.sleep(0.006)  # leave more than t3.5 after the previous response
        self.port.reset_input_buffer()
        self.trace("TX " + packet.hex(" ").upper())
        start = time.monotonic()
        self.port.write(packet)
        self.port.flush()
        reply = read_exact(self.port, 2)
        if reply[0] != STATION or reply[1] not in (fc, fc | 0x80):
            raise ProtocolError("unexpected station or function: " + reply.hex(" "))
        if reply[1] & 0x80:
            reply += read_exact(self.port, 3)
        elif fc == 3:
            reply += read_exact(self.port, 1)
            if reply[2] != 2 * value:
                raise ProtocolError(f"unexpected read byte count {reply[2]}")
            reply += read_exact(self.port, reply[2] + 2)
        else:
            reply += read_exact(self.port, 6)
        ms = (time.monotonic() - start) * 1000
        self.trace(f"RX {reply.hex(' ').upper()}  [{ms:.1f} ms PC round trip]")
        if crc16(reply):
            raise ProtocolError("bad response CRC")
        if reply[1] & 0x80:
            raise SlaveException(reply[2])
        if fc == 6 and reply != packet:
            raise ProtocolError("write echo mismatch")
        return reply

    def read_all(self):
        reply = self.exchange(3, 0, 6)
        return struct.unpack(">6H", reply[3:-2])

    def write(self, address, value):
        self.exchange(6, address, value)


def require(condition, message):
    if not condition:
        raise ProtocolError(message)


def smoke(master):
    original = master.read_all()
    require(original[0] in (0, 1), "invalid LED state")
    require(original[1] <= 4095 and original[2] == original[1] * 3300 // 4095,
            "ADC and millivolt registers disagree")
    try:
        for state in (1, 0):
            master.write(0, state)
            require(master.read_all()[0] == state, f"LED readback failed for {state}")
        master.write(5, 0xa55a)
        require(master.read_all()[5] == 0xa55a, "aux readback failed")
        try:
            master.write(1, 0)
        except SlaveException as error:
            require(error.code == 2, "unexpected read-only exception")
        else:
            raise ProtocolError("read-only write was accepted")
    finally:
        try:
            master.write(5, original[5])
        finally:
            master.write(0, original[0])
    restored = master.read_all()
    require((restored[0], restored[5]) == (original[0], original[5]), "restore failed")
    return restored


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="e.g. COM4 or /dev/ttyUSB0")
    commands = parser.add_subparsers(dest="cmd", required=True)
    commands.add_parser("read")
    commands.add_parser("smoke", help="exercise LED/aux and restore their original values")
    led = commands.add_parser("led")
    led.add_argument("state", choices=("on", "off"))
    args = parser.parse_args()
    try:
        import serial
    except ImportError:
        parser.error("install pyserial with: python -m pip install -r tools/requirements.txt")
    try:
        with serial.Serial(args.port, 19200, bytesize=serial.EIGHTBITS,
                           parity=serial.PARITY_EVEN, stopbits=serial.STOPBITS_ONE,
                           timeout=0.7, write_timeout=0.7) as port:
            client = Master(port)
            if args.cmd == "smoke":
                values = smoke(client)
                print("PASS: register checks and restoration")
            else:
                if args.cmd == "led":
                    expected = int(args.state == "on")
                    client.write(0, expected)
                values = client.read_all()
                if args.cmd == "led":
                    require(values[0] == expected, "LED readback mismatch")
            print("  ".join(f"{key}={v}" for key, v in zip(REG_NAMES, values)))
    except (OSError, ProtocolError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
