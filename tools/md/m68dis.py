# 68000 disassembly of a Mega Drive ROM (needs capstone):
#   python3 -I tools/md/m68dis.py <rom.md> <hex address> <count>
import sys, capstone
rom, start, n = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
d = open(rom, 'rb').read()
md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_BIG_ENDIAN | capstone.CS_MODE_M68K_000)
md.skipdata = True
for i, ins in enumerate(md.disasm(d[start:start + n * 10], start)):
    if i >= n: break
    print('%06x  %-8s %s' % (ins.address, ins.mnemonic, ins.op_str))
