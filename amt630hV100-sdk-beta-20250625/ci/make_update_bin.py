# -*- coding: utf-8 -*-
"""
make_update_bin.py - synthesize update.bin (complete upgrade package)

Format reverse-engineered from 630HV100升级包工具V2.8 output and verified
byte-for-byte against real packages (see ci/crc_probe.py):

  header (24 bytes, little-endian):
    +0   magic     'UPDF'
    +4   filenum   number of files[] entries
    +8   size      total package size in bytes
    +12  checksum  xcrc32 over whole file with this field zeroed
    +16  reserved1 = 0
    +20  reserved2 = 0
    +24  files[n]: { magic, offset, size }   (12 bytes each)
  data area starts at 0x1000; header area padded with 0xFF;
  each file 4KB-aligned; no trailing padding after the last file.

  xcrc32: CRC32, poly 0x04C11DB7, MSB-first, init 0xFFFFFFFF, no final xor
  (same algorithm as boot/STEPLDR/Src/crc32.c used by the bootloader to
  verify the package).

Usage:
  python make_update_bin.py <app.bin> <bootanim.bin> <rom.bin> <out.bin> [--product DC001]

  --product <name>: write the product model code into the header's
    reserved1 field (firmware compares it with HCN_PRODUCT_ID in
    hcn_config.h; mismatched packages are rejected on update).
    Omitted -> reserved1 = 0 = wildcard package, accepted by any model.
"""
import struct
import sys

POLY = 0x04C11DB7
ALIGN = 0x1000
HDR_SIZE = 24
PAD = b'\xff'

# product model registry: name -> 4 raw ASCII bytes stored in reserved1
# firmware side: hcn_config.h HCN_PRODUCT_ID = same 4 bytes as little-endian uint32
PRODUCT_CODES = {
    'QIJI':  b'QJ01',   # 骐骥, 0x31304A51 (当前机型)
    'DC001': b'DC01',   # 0x31304344
    'TEST':  bytes([0x11, 0x11, 0x11, 0x11]),   # 0x11111111, 随正式包发布的测试编号
}

_table = []
for _i in range(256):
    _c = _i << 24
    for _ in range(8):
        _c = ((_c << 1) ^ POLY) & 0xFFFFFFFF if (_c >> 31) else (_c << 1) & 0xFFFFFFFF
    _table.append(_c)


def xcrc32(data, init=0xFFFFFFFF):
    crc = init
    for b in data:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _table[((crc >> 24) ^ b) & 0xFF]
    return crc


def align_up(v):
    return (v + ALIGN - 1) // ALIGN * ALIGN


def main(app_path, bani_path, roma_path, out_path, product=None):
    blobs = []
    for path, magic in [(app_path, None), (bani_path, b'BANI'), (roma_path, b'ROMA')]:
        with open(path, 'rb') as f:
            data = f.read()
        blobs.append((data[:4] if magic is None else magic, data))

    data_off = align_up(HDR_SIZE + 12 * len(blobs))

    entries = []
    payload = bytearray()
    cur = data_off
    for magic, data in blobs:
        aligned = align_up(cur)
        payload.extend(PAD * (aligned - cur))
        entries.append((magic, aligned, len(data)))
        payload.extend(data)
        cur = aligned + len(data)
    total = cur

    # product model code -> reserved1 (0 = wildcard, no product check)
    product_id = 0
    if product:
        if product not in PRODUCT_CODES:
            print('[ERROR] unknown product %r, registered: %s' % (product, sorted(PRODUCT_CODES)))
            sys.exit(1)
        code = PRODUCT_CODES[product]
        product_id = struct.unpack('<I', code)[0]

    hdr = bytearray(PAD * data_off)
    struct.pack_into('<4sIIIII', hdr, 0, b'UPDF', len(blobs), total, 0, product_id, 0)
    for i, (magic, off, sz) in enumerate(entries):
        struct.pack_into('<4sII', hdr, HDR_SIZE + 12 * i, magic, off, sz)

    pkg = bytes(hdr) + bytes(payload)
    cksum = xcrc32(bytearray(pkg[:12]) + b'\x00\x00\x00\x00' + pkg[16:])
    struct.pack_into('<I', hdr, 12, cksum)

    with open(out_path, 'wb') as f:
        f.write(bytes(hdr) + payload)

    print('[OK] %s: %d bytes, checksum=%08X, product_id=%s(%08X)' %
          (out_path, len(pkg), cksum, product or 'wildcard', product_id))
    for magic, off, sz in entries:
        print('     file %s offset=0x%06X size=%d' % (magic.hex(), off, sz))


if __name__ == '__main__':
    args = sys.argv[1:]
    product = None
    if '--product' in args:
        i = args.index('--product')
        if i + 1 >= len(args):
            print(__doc__)
            sys.exit(1)
        product = args[i + 1]
        del args[i:i + 2]
    if len(args) != 4:
        print(__doc__)
        sys.exit(1)
    main(args[0], args[1], args[2], args[3], product)
