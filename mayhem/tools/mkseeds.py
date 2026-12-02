#!/usr/bin/env python3
"""Write the fuzz_sdcard seeds and the selftest's FAT12 fixture.

Builds a tiny FAT12 volume (32 sectors, 1 sector/cluster) by hand, holding
HELLO.TXT in the root and SUB/DATA.BIN in a subdirectory, then wraps it in the
fuzz_sdcard input layout (u16 LE N, N UART bytes, image). Deterministic; the
outputs are committed, so build.sh never runs this.

Also writes fuzz_dispatch seeds: UART1 command streams (primary, secondary, args),
one per command family.

usage: mkseeds.py <fuzz_sdcard seed dir> <fixture path> <fuzz_dispatch seed dir>
"""
import struct
import sys

SECTORS, SPC, RSVD, NFATS, ROOTENT, FATSZ = 32, 1, 1, 2, 16, 1
HELLO = b"Hello, PSLab!\n"
DATA = bytes(range(256)) * 3  # 768 bytes -> 2 clusters


def raw_dirent(name11, attr, clus, size):
    return struct.pack("<11sBBBHHHHHHHI", name11, attr, 0, 0, 0x6000, 0x5A8D, 0x5A8D, 0,
                       0x6000, 0x5A8D, clus, size)


def dirent(name, attr, clus, size):
    base, _, ext = name.partition(".")
    return raw_dirent((base.ljust(8) + ext.ljust(3)).encode(), attr, clus, size)


def fat12(entries):
    fat = bytearray(FATSZ * 512)
    for n, v in entries.items():
        off = n * 3 // 2
        if n & 1:
            fat[off] = (fat[off] & 0x0F) | ((v << 4) & 0xF0)
            fat[off + 1] = (v >> 4) & 0xFF
        else:
            fat[off] = v & 0xFF
            fat[off + 1] = (fat[off + 1] & 0xF0) | ((v >> 8) & 0x0F)
    return bytes(fat)


def image():
    img = bytearray(SECTORS * 512)
    bs = struct.pack("<3s8sHBHBHHBHHHII", b"\xEB\x3C\x90", b"MSDOS5.0", 512, SPC, RSVD,
                     NFATS, ROOTENT, SECTORS, 0xF8, FATSZ, 32, 1, 0, 0)
    bs += struct.pack("<BBBI11s8s", 0x80, 0, 0x29, 0x1234ABCD, b"PSLAB      ", b"FAT12   ")
    img[:len(bs)] = bs
    img[510:512] = b"\x55\xAA"
    # clusters: 2 HELLO.TXT, 3 SUB dir, 4-5 SUB/DATA.BIN
    fat = fat12({0: 0xFF8, 1: 0xFFF, 2: 0xFFF, 3: 0xFFF, 4: 5, 5: 0xFFF})
    for i in range(NFATS):
        s = RSVD + i * FATSZ
        img[s * 512:s * 512 + len(fat)] = fat
    root = RSVD + NFATS * FATSZ
    data0 = root + ROOTENT * 32 // 512

    def clus(c):
        return (data0 + (c - 2) * SPC) * 512

    r = root * 512
    img[r:r + 32] = dirent("HELLO.TXT", 0x20, 2, len(HELLO))
    img[r + 32:r + 64] = dirent("SUB", 0x10, 3, 0)
    img[clus(2):clus(2) + len(HELLO)] = HELLO
    d = clus(3)
    img[d:d + 32] = raw_dirent(b".          ", 0x10, 3, 0)
    img[d + 32:d + 64] = raw_dirent(b"..         ", 0x10, 0, 0)
    img[d + 64:d + 96] = dirent("DATA.BIN", 0x20, 4, len(DATA))
    img[clus(4):clus(4) + len(DATA)] = DATA
    return bytes(img)


def seed(uart, img):
    return struct.pack("<H", len(uart)) + uart + img


def main():
    out, fixture = sys.argv[1], sys.argv[2]
    img = image()
    with open(fixture, "wb") as f:
        f.write(img)
    seeds = {
        "read_hello": b"\x01HELLO.TXT\x00",
        "info_hello": b"\x03HELLO.TXT\x00",
        "read_subdir": b"\x01SUB/DATA.BIN\x00",
        "write_then_read": b"\x02NEW.TXT\x00\x08" + struct.pack("<I", 5) + b"abcde"
                           + b"\x01NEW.TXT\x00",
        "append_then_info": b"\x02HELLO.TXT\x00\x30" + struct.pack("<I", 3) + b"xyz"
                            + b"\x03HELLO.TXT\x00",
    }
    for name, uart in seeds.items():
        with open(f"{out}/{name}", "wb") as f:
            f.write(seed(uart, img))
    u16 = lambda v: struct.pack("<H", v)
    dispatch = {
        "version": b"\x0b\x05\x0b\x06\x0b\x07",
        "buffer_fill_retrieve": b"\x0b\x1b" + u16(10) + u16(3) + u16(0x1111) + u16(0x2222)
                                + u16(0x3333) + b"\x0b\x08" + u16(10) + u16(3),
        "buffer_clear_fetch": b"\x0b\x0a" + u16(0) + u16(8) + b"\x0a\x08" + u16(4) + b"\x01"
                              + b"\x0a\x09" + u16(4) + b"\x00",
        "spi": b"\x03\x05" + u16(0x0123) + b"\x03\x06\x02\x00\xaa\x55"
               + b"\x03\x0a\x02\x00",
        "i2c": b"\x04\x0a" + u16(0x272) + b"\x04\x01\x50\x04\x02\x10\x04\x03"
               + b"\x04\x0c\x50\x10\x02\xab\xcd" + b"\x04\x0b\x50\x10\x02",
        "rtc": b"\x0d\x01" + bytes([0x30, 0x59, 0x23, 0x04, 0x13, 0x04, 0x21]) + b"\x0d\x03",
        "wavegen": b"\x07\x03" + u16(1000) + u16(500) + b"\x02" + b"\x07\x0f"
                   + bytes(range(64)) + b"\x07\x12",
        "logic_analyzer": b"\x0a\x04" + u16(100) + b"\x01\x02\x0a\x0b\x0a\x11",
        "oscilloscope": b"\x02\x01\x03" + u16(100) + u16(10) + b"\x02\x05\x01" + u16(512)
                        + b"\x02\x06",
        "power_source": b"\x06\x03\x01" + u16(2048),
        "sensors": b"\x0b\x19\x01\x0b\x1a\x0b\x18",
        "sdcard_no_card": b"\x0e\x01HELLO.TXT\x00\x0e\x03HELLO.TXT\x00",
    }
    if len(sys.argv) > 3:
        for name, uart in dispatch.items():
            with open(f"{sys.argv[3]}/{name}", "wb") as f:
                f.write(uart)


if __name__ == "__main__":
    main()
