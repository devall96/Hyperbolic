#!/usr/bin/env python3
"""Small helpers for reading a GBA ROM while reverse-engineering.

    python tools/re/romtool.py <rom> bl <addr> [<addr> ...]     Thumb BL targets at these addresses
    python tools/re/romtool.py <rom> lit <addr> <pc-offset>     the word a Thumb `ldr rX,[pc,#off]` at addr loads
    python tools/re/romtool.py <rom> words <addr> [count]       32-bit words
    python tools/re/romtool.py <rom> bytes <addr> [count]       bytes
    python tools/re/romtool.py <rom> calls <start> <end>        every Thumb BL in [start, end) with its target

Addresses are GBA addresses (0x08......). With --iwram <rom-addr>, addresses in
0x03...... are read from the copy of IWRAM code that starts at that ROM address.
"""
import struct
import sys


def main():
    args = sys.argv[1:]
    iwram = None
    if "--iwram" in args:
        i = args.index("--iwram")
        iwram = int(args[i + 1], 0)
        del args[i:i + 2]
    rom = open(args[0], "rb").read()
    cmd = args[1]
    nums = [int(a, 0) for a in args[2:]]

    def off(addr):
        if addr >> 24 == 3 and iwram is not None:
            return iwram - 0x08000000 + (addr - 0x03000000)
        return addr - 0x08000000

    def u16(addr):
        return struct.unpack_from("<H", rom, off(addr))[0]

    def u32(addr):
        return struct.unpack_from("<I", rom, off(addr))[0]

    def bl_target(addr):
        hi, lo = u16(addr), u16(addr + 2)
        if hi >> 11 != 0x1E or lo >> 11 not in (0x1F, 0x1D):
            return None
        imm = ((hi & 0x7FF) << 12) | ((lo & 0x7FF) << 1)
        if imm & 0x400000:
            imm -= 0x800000
        return (addr + 4 + imm) & 0xFFFFFFFF

    if cmd == "bl":
        for a in nums:
            t = bl_target(a)
            print("%08X -> %s" % (a, "%08X" % t if t is not None else "not a BL"))
    elif cmd == "lit":
        a, o = nums
        ea = ((a + 4) & ~3) + o
        print("%08X: [%08X] = %08X" % (a, ea, u32(ea)))
    elif cmd == "words":
        a, n = nums[0], (nums[1] if len(nums) > 1 else 8)
        for i in range(n):
            print("%08X: %08X" % (a + 4 * i, u32(a + 4 * i)))
    elif cmd == "bytes":
        a, n = nums[0], (nums[1] if len(nums) > 1 else 64)
        data = rom[off(a):off(a) + n]
        for i in range(0, n, 16):
            print("%08X: %s" % (a + i, " ".join("%02X" % b for b in data[i:i + 16])))
    elif cmd == "calls":
        a, end = nums
        while a < end:
            t = bl_target(a)
            if t is not None:
                print("%08X -> %08X" % (a, t))
                a += 4
            else:
                a += 2
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
