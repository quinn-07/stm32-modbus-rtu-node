"""Run from the repository root: python -m unittest discover -s tests -v."""
import ctypes as ct
import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import master

OUT = ROOT / "build-host"
EXE = OUT / ("wire.exe" if os.name == "nt" else "wire")
OLED = OUT / ("oled.exe" if os.name == "nt" else "oled")
DLL = OUT / ("modbus.dll" if os.name == "nt" else "libmodbus.so")
WORD = ct.c_uint16
BYTE = ct.c_uint8
lib = None


def setUpModule():
    global lib
    OUT.mkdir(exist_ok=True)
    cc = os.environ.get("CC") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("Host tests require a native C11 gcc or clang on PATH")
    flags = [cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-IApp"]
    subprocess.run(flags + ["-shared", "-fPIC", "App/modbus.c", "-o", str(DLL)], cwd=ROOT, check=True)
    subprocess.run(flags + ["-Itests/hal", "tests/wire_fixture.c", "App/modbus.c",
                            "App/transport.c", "App/dht11.c", "App/dht_decode.c", "-o", str(EXE)],
                   cwd=ROOT, check=True)
    subprocess.run(flags + ["-Itests/hal", "tests/oled_fixture.c", "App/oled.c", "-o", str(OLED)],
                   cwd=ROOT, check=True)
    lib = ct.CDLL(str(DLL))
    lib.modbus_process.argtypes = [ct.POINTER(WORD), ct.POINTER(BYTE), ct.c_size_t, ct.POINTER(BYTE)]
    lib.modbus_process.restype = ct.c_size_t
    lib.adc_millivolts.argtypes = [WORD]
    lib.adc_millivolts.restype = WORD


def with_crc(payload):
    return payload + master.crc16(payload).to_bytes(2, "little")


def process(regs, data):
    dest = (BYTE * 64)()
    source = (BYTE * len(data)).from_buffer_copy(data)
    size = lib.modbus_process(regs, source, len(data), dest)
    return bytes(dest[:size])


class Protocol(unittest.TestCase):
    def setUp(self):
        self.regs = (WORD * 6)(0, 1909, 1538, 25, 52, 0)

    def test_three_published_vectors(self):
        for fc, addr, val, wire in ((6, 0, 1, "010600000001480a"),
                                    (6, 0, 0, "01060000000089ca"),
                                    (3, 0, 6, "010300000006c5c8")):
            self.assertEqual(master.request(fc, addr, val), bytes.fromhex(wire))
        for cmd in ("010600000001480a", "01060000000089ca"):
            data = bytes.fromhex(cmd)
            self.assertEqual(process(self.regs, data), data)
            self.assertEqual(self.regs[0], data[5])
        self.assertEqual(process(self.regs, bytes.fromhex("010300000006c5c8")),
                         bytes.fromhex("01030c00000775060200190034000087de"))

    def test_all_legal_read_windows(self):
        for start in range(6):
            for n in range(1, 7 - start):
                actual = process(self.regs, master.request(3, start, n))
                expected = bytes((1, 3, 2*n)) + b"".join(v.to_bytes(2, "big") for v in self.regs[start:start+n])
                self.assertEqual(actual, with_crc(expected))

    def test_exception_codes_and_immutability(self):
        before = list(self.regs)
        for fc, address, value, exc in ((3, 6, 1, 2), (3, 5, 2, 2), (3, 65535, 2, 2),
                                       (3, 1, 125, 2), (3, 0, 0, 3), (3, 0, 126, 3),
                                       (6, 0, 2, 3), (6, 1, 10, 2), (6, 4, 25, 2),
                                       (6, 65535, 1, 2), (0x10, 0, 1, 1)):
            self.assertEqual(process(self.regs, master.request(fc, address, value)),
                             with_crc(bytes((1, fc | 0x80, exc))))
        self.assertEqual(list(self.regs), before)

    def test_bad_crc_every_bit_is_silent(self):
        data = master.request(6, 0, 1)
        for bit in range(64):
            damaged = bytearray(data)
            damaged[bit // 8] ^= 1 << (bit % 8)
            self.assertEqual(process(self.regs, damaged), b"")
        self.assertEqual(self.regs[0], 0)

    def test_short_wrong_address_and_oversized(self):
        good = master.request(6, 0, 1)
        for size in range(8):
            self.assertEqual(process(self.regs, good[:size]), b"")
        for data in (with_crc(b"\x02" + good[1:-2]), with_crc(b"\x01\x06" + bytes(62))):
            self.assertEqual(process(self.regs, data), b"")
        self.assertEqual(process(self.regs, with_crc(b"\x01\x06\x01")), with_crc(b"\x01\x86\x03"))
        self.assertEqual(self.regs[0], 0)

    def test_broadcasts_and_aux(self):
        for fc, addr, val, expected in ((6, 5, 0xa55a, 0xa55a), (6, 0, 9, 0xa55a),
                                        (3, 0, 6, 0xa55a), (0x10, 0, 1, 0xa55a)):
            msg = with_crc(b"\x00" + master.request(fc, addr, val)[1:-2])
            self.assertEqual(process(self.regs, msg), b"")
            self.assertEqual(self.regs[5], expected)
        self.assertEqual(self.regs[0], 0)

    def test_all_4096_adc_codes(self):
        for raw in range(4096):
            self.assertEqual(lib.adc_millivolts(raw), raw * 3300 // 4095)


class TimedWire(unittest.TestCase):
    def run_case(self, case):
        subprocess.run([str(EXE), case], check=True)

    def test_dma_bank_ownership(self): self.run_case("ownership")
    def test_idle_short_invalid_and_full_gaps(self): self.run_case("gap")
    def test_dma_full_overlong_and_resync(self): self.run_case("overflow")
    def test_uart_error_recovery(self): self.run_case("uart-error")
    def test_microsecond_counter_wrap(self): self.run_case("wrap")
    def test_dht_missing_and_hotplug(self): self.run_case("dht-timeout")
    def test_dht_checksum_preserves_sample(self): self.run_case("dht-checksum")
    def test_dht_ambiguous_pulse_rejected(self): self.run_case("dht-pulse")


class Display(unittest.TestCase):
    def test_page_layout_and_frame_lifetime(self):
        subprocess.run([str(OLED), "frame"], check=True)

    def test_nack_stuck_busy_timeout_and_reconnect(self):
        subprocess.run([str(OLED), "recovery"], check=True)


class MemoryPort:
    def __init__(self, mutate=lambda x: x):
        self.regs = (WORD * 6)(1, 1909, 1538, 25, 52, 1234)
        self.buffer = b""
        self.mutate = mutate

    def reset_input_buffer(self):
        self.buffer = b""

    def write(self, data):
        self.buffer = self.mutate(process(self.regs, data))
        return len(data)

    def flush(self):
        pass

    def read(self, count):
        result, self.buffer = self.buffer[:count], self.buffer[count:]
        return result


class HostClient(unittest.TestCase):
    def client(self, port):
        return master.Master(port, trace=lambda line: None)

    def test_smoke_against_production_c(self):
        port = MemoryPort()
        master.smoke(self.client(port))
        self.assertEqual(list(port.regs), [1, 1909, 1538, 25, 52, 1234])

    def test_corrupt_response_crc(self):
        with self.assertRaisesRegex(master.ProtocolError, "CRC"):
            self.client(MemoryPort(lambda x: x[:-1] + bytes([x[-1] ^ 1]))).read_all()

    def test_wrong_echo_and_short_response(self):
        with self.assertRaisesRegex(master.ProtocolError, "echo"):
            self.client(MemoryPort(lambda x: master.request(6, 0, 0))).write(0, 1)
        with self.assertRaisesRegex(master.ProtocolError, "timeout"):
            self.client(MemoryPort(lambda x: x[:-1])).read_all()

    def test_wrong_station_and_byte_count(self):
        with self.assertRaisesRegex(master.ProtocolError, "station"):
            self.client(MemoryPort(lambda x: b"\x02" + x[1:])).read_all()
        with self.assertRaisesRegex(master.ProtocolError, "count"):
            self.client(MemoryPort(lambda x: x[:2] + b"\x02" + x[3:])).read_all()
