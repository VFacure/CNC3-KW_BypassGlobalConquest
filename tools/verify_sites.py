"""Static check of src/kw12_sites.h against a Kane's Wrath 1.2 executable (no game process involved).

usage: python -I tools/verify_sites.py sandbox/exe/cnc3ep1.dat

Checks:
  - the executable's canonical SHA-256 (LAA bit cleared) is the one the plugin requires;
  - every gate in bgc_gates[] matches the executable byte for byte;
  - both vtable slots hold the functions the header says;
  - the strings the plugin relies on exist where the code uses them (the labels it redirects, the
    "<Local Player's Enemies>" token, PLAYER_KILL in the script-action table);
  - the calling conventions the plugin assumes: the return instruction of each called function.
Exit code 0 = all good.
"""
import hashlib
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
HEADER = HERE.parent / "src" / "kw12_sites.h"


class Image:
    def __init__(self, path):
        self.raw = Path(path).read_bytes()
        pe = struct.unpack_from("<I", self.raw, 0x3C)[0]
        assert self.raw[pe:pe + 4] == b"PE\0\0", "not a PE file"
        self.pe = pe
        nsec = struct.unpack_from("<H", self.raw, pe + 6)[0]
        optsize = struct.unpack_from("<H", self.raw, pe + 20)[0]
        self.base = struct.unpack_from("<I", self.raw, pe + 24 + 28)[0]
        self.sections = []
        off = pe + 24 + optsize
        for i in range(nsec):
            name, vsize, va, rsize, rptr = struct.unpack_from("<8sIIII", self.raw, off + 40 * i)
            self.sections.append((va, max(vsize, rsize), rptr, rsize))

    def read(self, addr, n):
        rva = addr - self.base
        for va, size, rptr, rsize in self.sections:
            if va <= rva < va + size:
                o = rva - va
                if o + n > rsize:
                    raise ValueError("address %08X beyond raw data" % addr)
                return self.raw[rptr + o:rptr + o + n]
        raise ValueError("address %08X not in any section" % addr)

    def canonical_sha256(self):
        b = bytearray(self.raw)
        ch = self.pe + 22
        struct.pack_into("<H", b, ch, struct.unpack_from("<H", b, ch)[0] & ~0x20)
        return hashlib.sha256(b).hexdigest()


def parse_header():
    text = HEADER.read_text(encoding="utf-8")
    defines = {m.group(1): m.group(2) for m in re.finditer(r"#define\s+(\w+)\s+(\S+)", text)}

    def val(tok):
        tok = tok.strip()
        if tok in defines:
            return val(defines[tok])
        return int(tok.rstrip("uU"), 0)

    gates = []
    for m in re.finditer(r'\{\s*"([^"]+)",\s*(\w+),\s*(\d+),\s*\{([^}]*)\}\s*\}', text):
        bytes_ = bytes(int(x, 0) for x in m.group(4).split(",") if x.strip())
        gates.append((m.group(1), val(m.group(2)), int(m.group(3)), bytes_))
    sha = re.search(r'BGC_EXE_SHA256_CANON\s+"([0-9a-f]{64})"', text).group(1)
    return defines, val, gates, sha


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    img = Image(sys.argv[1])
    defines, val, gates, sha = parse_header()
    fails = 0

    def check(ok, what):
        nonlocal fails
        print(("ok    " if ok else "FAIL  ") + what)
        if not ok:
            fails += 1

    check(img.canonical_sha256() == sha, "canonical SHA-256 is %s" % sha)
    check(len(gates) >= 17, "%d gates parsed from the header" % len(gates))
    for what, at, n, b in gates:
        check(len(b) == n and img.read(at, n) == b, "gate %08X (%d bytes): %s" % (at, n, what))

    def u32(addr):
        return struct.unpack("<I", img.read(addr, 4))[0]

    check(u32(val("KW_OWNER_VT_RESTART_SLOT")) == val("KW_OWNER_ON_RESTART"), "owner vtable slot 5 holds onRestartClicked")
    check(u32(val("KW_GAMETEXT_VT_FETCH_SLOT")) == val("KW_GAMETEXT_FETCH"), "GameTextManager vtable +0x40 holds fetch")

    # Strings: each must be a NUL-terminated string referenced by a push imm32 at the documented place.
    def push_of(addr):
        return struct.unpack("<I", img.read(addr + 1, 4))[0]

    def cstr(addr):
        s = img.read(addr, 64)
        return s[:s.index(b"\0")].decode("latin1")

    check(cstr(push_of(0x98BA01)) == "GUI:TacticalPauseDialogRestartButton", "pause menu RESTART label pushed at 0098BA01")
    check(cstr(push_of(0x97405B)) == "GUI:AreYouSureYouWantToRestartMessage", "restart confirmation text pushed at 0097405B")
    check(cstr(push_of(0x97406E)) == "GUI:RestartMission", "restart confirmation title pushed at 0097406E")
    check(cstr(push_of(0x98BA2E)) == "APT:Forfeit", "Global Conquest exit label (SURRENDER) pushed at 0098BA2E")
    check(cstr(push_of(0x611A08)) == "<Local Player's Enemies>", "'<Local Player's Enemies>' token compared at 00611A08")
    check(cstr(push_of(0x5F8128)) == "PLAYER_KILL", "script action PLAYER_KILL registered at 005F8128")

    # Calling conventions: the return of each called function (thiscall, callee pops its stack arguments).
    rets = [("getPlayersWithRelationship (3 args)", 0x57DEB5, b"\xc2\x0c\x00"),
            ("getEachPlayerFromMask (1 arg)", 0x57079A, b"\xc2\x04\x00"),
            ("killPlayer (no args)", 0x580076, b"\xc3"),
            ("onRestartClicked (no args)", 0x97408E, b"\xc3"),
            ("GameTextManager::fetch (2 args)", 0x558706, b"\xc2\x08\x00"),
            ("isRestartAllowed (no args)", 0x973C70, b"\xc3")]
    for what, at, b in rets:
        check(img.read(at, len(b)) == b, "return of %s at %08X" % (what, at))

    print("%s: %d failed" % ("FAIL" if fails else "PASS", fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
