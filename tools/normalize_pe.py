"""Makes a linked PE file reproducible: zeroes the COFF header TimeDateStamp (the only field Zig 0.13's linker
fills with the build time when the output is stripped). usage: python -I tools/normalize_pe.py <file.dll>"""
import struct
import sys

path = sys.argv[1]
b = bytearray(open(path, "rb").read())
pe = struct.unpack_from("<I", b, 0x3C)[0]
if b[pe:pe + 4] != b"PE\0\0":
    sys.exit("not a PE file: " + path)
struct.pack_into("<I", b, pe + 8, 0)
open(path, "wb").write(b)
