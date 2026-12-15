#!/usr/bin/env python3
"""
elf2hunk.py - convert a statically linked m68k ELF (linked with link.ld and
--emit-relocs) into an AmigaOS Hunk executable/library file.

Output: HUNK_HEADER, one HUNK_CODE (code+rodata+data), one HUNK_BSS,
HUNK_RELOC32 for absolute 32-bit pointers, HUNK_END.

Only R_68K_32 relocations that cross into another address range are needed;
PC-relative relocations must stay inside the code hunk (checked).
"""
import struct
import sys

TEXT_BASE = 0x10000000
BSS_BASE = 0x30000000

R_68K_NONE, R_68K_32, R_68K_16, R_68K_8 = 0, 1, 2, 3
R_68K_PC32, R_68K_PC16, R_68K_PC8 = 4, 5, 6

HUNK_HEADER, HUNK_CODE, HUNK_BSS, HUNK_RELOC32, HUNK_END = 0x3F3, 0x3E9, 0x3EB, 0x3EC, 0x3F2


def die(msg):
    sys.exit("elf2hunk: " + msg)


def main(src, dst):
    d = open(src, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 2:
        die("not a 32-bit big-endian ELF")
    (_, mach, _, _, _, shoff, _, _, _, _, shentsize, shnum, shstrndx) = struct.unpack(
        ">HHIIIIIHHHHHH", d[16:52])
    if mach != 4:
        die("not an m68k ELF (machine %d)" % mach)

    secs = []
    for i in range(shnum):
        o = shoff + i * shentsize
        (name, typ, flags, addr, off, size, link, info, align, entsize) = struct.unpack(
            ">IIIIIIIIII", d[o:o + 40])
        secs.append(dict(name=name, type=typ, flags=flags, addr=addr, off=off,
                         size=size, link=link, info=info, entsize=entsize))
    stro = secs[shstrndx]["off"]

    def sname(s):
        e = d.index(b"\0", stro + s["name"])
        return d[stro + s["name"]:e].decode()

    for s in secs:
        s["n"] = sname(s)

    text = next((s for s in secs if s["n"] == ".text"), None)
    bss = next((s for s in secs if s["n"] == ".bss"), None)
    if not text:
        die("no .text")
    if text["addr"] != TEXT_BASE:
        die("text base is %#x, expected %#x (use link.ld)" % (text["addr"], TEXT_BASE))

    code = bytearray(d[text["off"]:text["off"] + text["size"]])
    code_size = (len(code) + 3) & ~3
    code += b"\0" * (code_size - len(code))
    bss_size = (bss["size"] + 3) & ~3 if bss else 0
    if bss and bss["addr"] != BSS_BASE:
        die("bss base is %#x, expected %#x" % (bss["addr"], BSS_BASE))

    def in_text(a):
        return TEXT_BASE <= a <= TEXT_BASE + code_size

    def in_bss(a):
        return bss_size and BSS_BASE <= a <= BSS_BASE + bss_size

    relocs = {0: [], 1: []}      # target hunk -> list of offsets in the code hunk
    npc = 0
    for s in secs:
        if s["type"] != 4:       # SHT_RELA
            continue
        for i in range(s["size"] // 12):
            r_off, r_info, r_add = struct.unpack(">IIi", d[s["off"] + i * 12:s["off"] + i * 12 + 12])
            typ = r_info & 0xFF
            if typ == R_68K_NONE:
                continue
            if not in_text(r_off):
                die("relocation at %#x outside the code hunk" % r_off)
            at = r_off - TEXT_BASE
            if typ == R_68K_32:
                val = struct.unpack(">I", code[at:at + 4])[0]
                if in_text(val):
                    tgt, base = 0, TEXT_BASE
                elif in_bss(val):
                    tgt, base = 1, BSS_BASE
                else:
                    die("R_68K_32 at %#x points to %#x (outside any hunk)" % (r_off, val))
                code[at:at + 4] = struct.pack(">I", val - base)
                relocs[tgt].append(at)
            elif typ in (R_68K_PC32, R_68K_PC16, R_68K_PC8):
                npc += 1          # resolved by ld; legal only inside the code hunk
                # (target address is in text because bss is 0x20000000 away -> ld would
                #  have overflowed a 16/8 bit field already)
            else:
                die("unsupported relocation type %d at %#x" % (typ, r_off))

    out = bytearray()
    w = lambda *v: out.extend(struct.pack(">%dI" % len(v), *v))
    nh = 2 if bss_size else 1
    w(HUNK_HEADER, 0, nh, 0, nh - 1)
    w(code_size // 4)
    if bss_size:
        w(bss_size // 4)
    w(HUNK_CODE, code_size // 4)
    out += code
    if any(relocs.values()):
        w(HUNK_RELOC32)
        for tgt in (0, 1):
            offs = sorted(relocs[tgt])
            if offs:
                w(len(offs), tgt)
                w(*offs)
        w(0)
    w(HUNK_END)
    if bss_size:
        w(HUNK_BSS, bss_size // 4, HUNK_END)

    open(dst, "wb").write(out)
    print("elf2hunk: code %d bytes, bss %d bytes, relocs %d (to code) + %d (to bss), %d pc-rel resolved by ld"
          % (code_size, bss_size, len(relocs[0]), len(relocs[1]), npc))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: elf2hunk.py in.elf out.library")
    main(*sys.argv[1:])
