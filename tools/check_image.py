"""Compare Intel HEX and BIN and check the STM32F103C8 flash and vector layout."""
import argparse
import struct
from pathlib import Path

FLASH = 0x08000000
RAM = 0x20000000
FLASH_BYTES = 64 * 1024
RAM_BYTES = 20 * 1024
# Table indices, including the initial stack and the sixteen core entries.
VECTORS = {"reset": 1, "SysTick": 15, "EXTI1": 23, "DMA1_CH5": 31, "ADC1_2": 34,
           "TIM2": 44, "I2C1_EV": 47, "I2C1_ER": 48, "USART1": 53, "EXTI15_10": 56}


def check_image(hex_path, bin_path):
    image = bin_path.read_bytes()
    if not (4 * (max(VECTORS.values()) + 1) <= len(image) <= FLASH_BYTES):
        raise ValueError("BIN length outside the target flash layout")
    covered = bytearray(len(image))
    base, eof = 0, False
    for line in hex_path.read_text(encoding="ascii").splitlines():
        if eof or not line.startswith(":"):
            raise ValueError("unexpected Intel HEX record")
        row = bytes.fromhex(line[1:])
        if len(row) < 5 or len(row) != row[0] + 5 or sum(row) & 255:
            raise ValueError("Intel HEX record length or checksum mismatch")
        offset = int.from_bytes(row[1:3], "big")
        kind, data = row[3], row[4:-1]
        if kind == 0:
            start = base + offset - FLASH
            end = start + len(data)
            if start < 0 or end > len(image) or any(covered[start:end]):
                raise ValueError("invalid or overlapping load address")
            if image[start:end] != data:
                raise ValueError(f"BIN and HEX differ at 0x{FLASH + start:08X}")
            covered[start:end] = bytes([1]) * len(data)
        elif kind in (2, 4) and len(data) == 2 and not offset:
            base = int.from_bytes(data, "big") << (4 if kind == 2 else 16)
        elif kind == 1 and not data and not offset:
            eof = True
        elif kind not in (3, 5) or len(data) != 4 or offset:
            raise ValueError("unsupported record")
    if not eof or not covered[0] or not covered[-1]:
        raise ValueError("missing EOF or image boundary")
    # objcopy fills any gaps between loadable sections with zero in a flat BIN.
    if any(v for v, written in zip(image, covered) if not written):
        raise ValueError("nonzero BIN data absent from HEX")
    sp, = struct.unpack_from("<I", image)
    if not (RAM < sp <= RAM + RAM_BYTES and sp % 8 == 0):
        raise ValueError("initial stack pointer outside aligned SRAM")
    handlers = set()
    for name, index in VECTORS.items():
        entry, = struct.unpack_from("<I", image, index * 4)
        if not (entry & 1 and FLASH <= entry - 1 < FLASH + len(image)) or entry in handlers:
            raise ValueError(f"invalid or aliased interrupt vector: {name}")
        handlers.add(entry)
    return len(image), sp


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hex", type=Path)
    parser.add_argument("bin", type=Path)
    args = parser.parse_args()
    size, stack = check_image(args.hex, args.bin)
    print(f"PASS: {size} bytes, initial SP 0x{stack:08X}, {len(VECTORS)} distinct Thumb handlers")
