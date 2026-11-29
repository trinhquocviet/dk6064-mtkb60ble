#!/usr/bin/env python3
"""Tests scripts/stamp_image.py and writes a stamped sample for the C-side check (test_firmware.c).

Run: python3 -I tests/test_image_stamp.py <out_sample.bin>   (from firmware/mtkb60ble)
"""
import os
import random
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.abspath(os.path.join(HERE, '..', '..', '..', 'scripts')))
import stamp_image  # noqa: E402


def fail(msg):
    print('FAIL: ' + msg)
    sys.exit(1)


def main():
    out = sys.argv[1]
    # 1. CRC-32/MPEG-2 check value ("123456789" -> 0x0376E6E7)
    if stamp_image.crc32_mpeg2(b'123456789') != 0x0376E6E7:
        fail('crc32_mpeg2 check value')
    print('ok: CRC-32/MPEG-2 check value 0x0376E6E7')

    # 2. Stamp a pseudo-random image (reserved slots zero), idempotent
    rnd = random.Random(0x6064)
    img = bytearray(rnd.getrandbits(8) for _ in range(4097))
    img[0x1C:0x24] = b'\x00' * 8
    crc, n = stamp_image.stamp(img, 0x10000)
    if n != 4100 or len(img) != 4100 or struct.unpack_from('<II', img, 0x1C) != (crc, n):
        fail('stamp layout')
    again = bytearray(img)
    if stamp_image.stamp(again, 0x10000) != (crc, n) or again != img:
        fail('stamp not idempotent')
    print('ok: stamp layout (crc @0x1C, len @0x20, padded to 4) + idempotent')

    # 3. Guards: oversize and non-empty foreign slots are refused
    try:
        stamp_image.stamp(bytearray(0x10004), 0x10000)
        fail('oversize image accepted')
    except ValueError:
        pass
    foreign = bytearray(1024)
    foreign[0x1C:0x20] = b'\x11\x22\x33\x44'
    foreign[0x20:0x24] = b'\x99\x00\x00\x00'
    try:
        stamp_image.stamp(foreign, 0x10000)
        fail('foreign reserved slots overwritten')
    except ValueError:
        pass
    print('ok: oversize / foreign reserved-slot guards')

    # 4. Real firmware image (if built) carries a valid stamp
    fw = os.path.join(HERE, '..', 'build', 'mtkb60ble.bin')
    if os.path.exists(fw):
        data = open(fw, 'rb').read()
        c, ln = struct.unpack_from('<II', data, 0x1C)
        if ln != len(data) or stamp_image.image_crc(data) != c:
            fail('build/mtkb60ble.bin stamp invalid')
        print('ok: build/mtkb60ble.bin stamp valid (len=%d crc=0x%08X)' % (ln, c))

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, 'wb') as f:
        f.write(img)
    print('ok: wrote C cross-check sample %s (zlib crc %08X)' % (out, zlib.crc32(img)))
    print('ALL IMAGE STAMP TESTS PASSED')


if __name__ == '__main__':
    main()
