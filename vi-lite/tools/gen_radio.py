"""VI-Patch's inject-mode radio (ZiZc3 and contributors), re-aimed from PPSA38500 01.002.001 to PPSA01547 01.003.001:
the in-game audio cave (src/ri_cave.h) and the prebuilt music player (src/vi_radio_elf.h). Only constants change.
Writes ../radio/radio_cave.h and ../radio/radio_player.h. Needs your own game files (see elf.py) and capstone."""
import os, re, struct, sys
import capstone
TOOLS = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(TOOLS, '..', 'radio') + os.sep
sys.path.insert(0, TOOLS)
from elf import Elf
new = Elf('01.003.001')
SRC = os.path.join(TOOLS, '..', '..', 'src') + os.sep
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True

OLD_CAVE, CAVE, RI_ST, TITLE_STG = 0xe802800, 0x8ec9b00, 0xe6e3e00, 0xe6e3e80
m = re.search(r'RI_CAVE_HEX\[\] = "([0-9a-f]+)"', open(SRC + 'ri_cave.h').read())
up = bytes.fromhex(m.group(1))
# (old start, length, new start)
RANGES = ((0xe7c6e00, 0x80, RI_ST), (0xe7bb860, 8, 0xe6d7f80), (0xdd42b98, 8, 0xdc5f198), (0x6049f0, 1, 0x5cc5e0),
          (0xe802c00, 0x80, 0xe6e3f40))                        # station bitmap (ri.c v2), 128 bytes of free bss
out, seen, pos = bytearray(up), {}, 0
for i in md.disasm(up, OLD_CAVE):
    pos += i.size
    t = off = None
    if (i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL)) and i.imm_size == 4:
        t, off = i.operands[0].imm, i.imm_offset
    elif 'rip' in i.op_str:
        t, off = i.address + i.size + i.disp, i.disp_offset
    if t is None or OLD_CAVE <= t < OLD_CAVE + len(up):
        continue
    n = next((nlo + t - lo for lo, ln, nlo in RANGES if lo <= t < lo + ln), None)
    assert n is not None, f'unknown target {t:#x} at {i.address:#x} {i.mnemonic} {i.op_str}'
    at = i.address - OLD_CAVE
    was = struct.unpack_from('<i', up, at + off)[0]
    assert i.address + i.size + was == t
    struct.pack_into('<i', out, at + off, was + (n - t) - (CAVE - OLD_CAVE))
    seen[t] = n
assert pos == len(up), 'cave not fully decoded'
for a, b in zip(md.disasm(up, OLD_CAVE), md.disasm(bytes(out), CAVE)):
    assert (a.mnemonic, a.size) == (b.mnemonic, b.size)
    if 'rip' in a.op_str:
        assert seen.get(a.address + a.size + a.disp, a.address + a.size + a.disp - OLD_CAVE + CAVE) == b.address + b.size + b.disp
assert new.rd(CAVE, len(out)) == bytes(len(out))                      # free in the file
assert struct.pack('<QQQ', 0xa2f1688, 8, 0x5cc5e0) in new.b           # the wave player vtable slot
open(OUT + 'radio_cave.h', 'w').write(f'#define RI_CAVE {CAVE:#x}u\n#define RI_ST {RI_ST:#x}u\n#define RI_VT 0xa2f1688u\n'
    f'#define RI_GENF 0x5cc5e0u\n#define RADIO_OBJ 0xdc08a10u\n#define RI_BM 0xe6e3f40u\nstatic const uint8_t RI_CODE[{len(out)}] = {{'
    + ','.join(map(str, out)) + '};\n')
print('cave', len(out), 'bytes; targets', {hex(k): hex(v) for k, v in sorted(seen.items())})

# ---- the player
t = open(SRC + 'vi_radio_elf.h').read()
B = bytearray(int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]{1,2}|\b\d{1,3}\b', t[t.index('{') + 1:t.rindex('}')]))
MAP = {0xe7c6cc0: TITLE_STG, 0xdcdbcb0: 0xdbf8000, 0xdcece4c: 0xdc0927c, 0xdcece58: 0xdc09288, 0xdcece68: 0xdc09298,
       0xad9857c: 0xacef23c, **{0xe7c6e00 + d: RI_ST + d for d in range(0, 0x80, 0x10)}}
shoff = struct.unpack_from('<Q', B, 40)[0]; es, n, _ = struct.unpack_from('<HHH', B, 58)
done, title = {}, 0
md2 = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md2.detail = True; md2.skipdata = True
for k in range(n):
    _, ty, fl, addr, off, size = struct.unpack_from('<IIQQQQ', B, shoff + es * k)
    if ty != 1 or not fl & 4:
        continue
    for i in md2.disasm(bytes(B[off:off + size]), addr):
        if i.id == 0:
            continue
        at = off + i.address - addr
        if i.mnemonic == 'movabs' and i.imm_size == 8 and i.operands[1].imm == int.from_bytes(b'PPSA3850', 'little'):
            B[at + i.imm_offset:at + i.imm_offset + 8] = b'PPSA0154'; title += 1
        elif i.mnemonic == 'xor' and i.op_str == 'rcx, 0x30' and title == 1 and i.imm_size == 1:
            B[at + i.imm_offset] = ord('7'); title += 1
        elif i.mnemonic == 'add' and i.imm_size == 4 and i.operands[1].imm in MAP:
            v = i.operands[1].imm
            struct.pack_into('<I', B, at + i.imm_offset, MAP[v]); done[v] = done.get(v, 0) + 1
assert title == 2, title
# nothing old is left anywhere in the file
for v in MAP:
    assert v.to_bytes(4, 'little') not in B, hex(v)
assert sum(done.values()) == 22 and len(done) == 11, (sum(done.values()), done)
print('player', len(B), 'bytes; replaced', sum(done.values()), 'constants +', title, 'title')

# ---- vi-lite's copy: the player as a header, and two small caves written for vi-lite
with open(OUT + 'radio_player.h', 'w') as f:
    f.write('/* VI-Patch\'s music player (vi-radio.elf, ZiZc3 and contributors), constants re-aimed to 01.003.001. */\n')
    f.write(f'static const unsigned char RADIO_PLAYER[{len(B)}] = {{' + ','.join(map(str, B)) + '};\n')

def rel(at, size, target):
    return struct.pack('<i', target - (at + size))

CAPC, BLANKC = 0x8ec9d80, 0x8ec9dc0
NAMES_SITE, NAMES_MENU, TRACK_SITE, CAP, BLANK_ST = 0x1e19c40, 0x8ecb880, 0xf9c0b0, 0xe6e3d80, 0xe6e3d88
NAMES_ORIG, TRACK_ORIG = new.rd(NAMES_SITE, 8), new.rd(TRACK_SITE, 7)
assert NAMES_ORIG == bytes.fromhex('554889e541574156') and TRACK_ORIG == bytes.fromhex('554889e5415653')

def cap_cave(chain):                                   # chain: what every other key goes to
    c = bytearray(bytes.fromhex('81fe864409fd7405'))   # cmp esi, 0xfd094486 / je capture
    c += b'\xe9' + rel(CAPC + 8, 5, CAPC + 34 if chain is None else chain)
    c += bytes.fromhex('4883ec08') + b'\xe8' + rel(CAPC + 17, 5, CAPC + 34) + bytes.fromhex('4883c408')
    c += bytes.fromhex('488905') + rel(CAPC + 26, 7, CAP) + b'\xc3'
    assert len(c) == 34
    c += NAMES_ORIG + b'\xe9' + rel(CAPC + 42, 5, NAMES_SITE + 8)      # stub: the lookup itself
    return bytes(c)

blank = bytearray(bytes.fromhex('483b3d') + rel(BLANKC, 7, BLANK_ST) + bytes.fromhex('750331c0c3'))
blank += TRACK_ORIG + b'\xe9' + rel(BLANKC + 19, 5, TRACK_SITE + 7)
for nm, base, code in (('cap+menu', CAPC, cap_cave(NAMES_MENU)), ('cap+orig', CAPC, cap_cave(None)), ('blank', BLANKC, bytes(blank))):
    ins = list(md.disasm(code, base))
    assert sum(i.size for i in ins) == len(code), nm
    print(f'--- {nm} ({len(code)} bytes)')
    for i in ins:
        print(f'   {i.address:#x}: {i.mnemonic} {i.op_str}')
    assert new.rd(base, len(code)) == bytes(len(code))
assert CAVE + len(out) <= CAPC and CAPC + 47 <= BLANKC
arr = lambda nm, b: f'static const uint8_t {nm}[{len(b)}] = {{' + ','.join(map(str, b)) + '};\n'
jmp = lambda site, to, n: b'\xe9' + rel(site, 5, to) + b'\x90' * (n - 5)
with open(OUT + 'radio_cave.h', 'a') as f:
    f.write(f'#define CAPC {CAPC:#x}u\n#define BLANKC {BLANKC:#x}u\n#define NAMES_SITE {NAMES_SITE:#x}u\n'
            f'#define TRACK_SITE {TRACK_SITE:#x}u\n#define CAP_RES {CAP:#x}u\n#define BLANK_ST {BLANK_ST:#x}u\n')
    f.write(arr('CAP_MENU', cap_cave(NAMES_MENU)) + arr('CAP_PLAIN', cap_cave(None)) + arr('BLANK_CODE', blank))
    f.write(arr('NAMES_ORIG', NAMES_ORIG) + arr('NAMES_MENUJ', jmp(NAMES_SITE, NAMES_MENU, 8)) + arr('NAMES_CAPJ', jmp(NAMES_SITE, CAPC, 8)))
    f.write(arr('TRACK_ORIG', TRACK_ORIG) + arr('TRACK_BLANKJ', jmp(TRACK_SITE, BLANKC, 7)))
