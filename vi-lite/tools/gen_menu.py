"""Build menu.h: a VI-PATCH settings tab for GTA VI 01.003.001 holding only our mods.
The layout of the row records, the string lookup and the four hooks are VI-Patch's (ZiZc3), moved to the new build."""
import json, os, re, struct, sys
TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TOOLS)
from find import md, new, old
from menu import ROWS
import capstone

GAME = {int(k, 16): v for k, v in json.load(open(TOOLS + '/menumap.json')).items()}
BASE = 0x400000                      # load address of the eboot: pointers in the data are absolute
AREA, AREA_END = 0xE6E2000, 0xE6E3C00   # unused page space after bss (the Vivid buffer starts at AREA_END)
CAVE_DELTA = -0xA0000                # old cave address -> unused page space after the new code

mem = {}
for a, n, o, p in ROWS:
    for i, b in enumerate(p):
        mem[a + i] = b
rd = lambda a, n: bytes(mem.get(a + i, 0) for i in range(n))
u32 = lambda a: struct.unpack('<I', rd(a, 4))[0]
u64 = lambda a: struct.unpack('<Q', rd(a, 8))[0]


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff
        h = (h + (h << 10)) & 0xffffffff
        h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff
    h ^= h >> 11
    return (h + (h << 15)) & 0xffffffff


out = bytearray(AREA_END - AREA)
top = AREA


def alloc(n, align=16):
    global top
    top = (top + align - 1) & -align
    a = top
    top += n
    assert top <= AREA_END, 'menu data does not fit'
    return a


def put(a, b):
    out[a - AREA:a - AREA + len(b)] = b


def q(*v):
    return struct.pack(f'<{len(v)}Q', *v)


PICTURE, GORE, START, CAMERA = 0x8A8B8F168, 0x93D2EC937, 0x5DB978DFC, 0x76E7A6C27
WORLD = 0xA0EFB93B8                  # VI-Patch's "World" section
S_FOV, DM_CH, D_FOV = 0xE6E3B00, 0xE6E3B20, 0xE6E3B40      # our data words, between the menu and Vivid
# id, old descriptor, section, title, description (None = keep VI-Patch's), patch group or None
SPEC = [
    ('vivid', 0x9eca2f0, PICTURE, 'Vivid', 'Richer and slightly brighter colors.', None),
    ('strength', 0x9ec97c0, PICTURE, 'Vivid Strength', 'How strong Vivid is: 0 to 10. 10 is full.', None),
    ('patch', 0x9eca1b0, PICTURE, None, None, 'No Vignette'),
    ('patch', 0x9ec96d0, PICTURE, None, None, 'No Motion Blur'),
    ('patch', 0x9eca200, PICTURE, None, None, 'No Dark Edges'),
    ('patch', 0x9eca250, PICTURE, None, None, 'No depth of field'),
    ('patch', 0x9eca2a0, PICTURE, None, None, 'No lens flare'),
    ('patch', 0x9ec9b30, GORE, None, None, 'Gore dead bodies'),
    ('patch', 0x9ec99f0, GORE, 'Explosion Dismemberment',
     'Explosions blow arms, legs and heads off.', 'Explosion dismemberment'),
    ('dm', 0x9ec9b80, GORE, 'Dismemberment',
     'How often bullets take limbs off. 0 = game default, 100 = always.', None),
    ('fov', 0x9ec9770, CAMERA, 'Third Person FOV',
     'Wider view on foot and in cars. 0 = game default, each step adds 5 %, 10 = 150 %.', None),
    ('freecam', 0x9ec9810, CAMERA, 'Freecam',   # donor: Gyro Aim
     'R3 + D-pad Left: free camera on / off. Left stick move, right stick look, R1 / L1 up / down, R2 faster, L2 slower.', None),
    ('radio', 0x9ec9860, CAMERA, 'Custom Radio',   # donor: Gyro Third Person
     'Your own music (in /data/vi-patch/radio) on the radio wheel. R2 / L2 on the wheel or L3 + D-pad Right / Left skip songs.', None),
    # the donors are upstream sliders we do not use (Color Filter, Filter Strength)
    ('weather', 0x9ec9950, WORLD, 'Weather',
     '0 = game. 1 Sunny, 2 Clear, 3 Scattered clouds, 4 Clouds, 5 Overcast, 6 Haze, 7 Misty, 8 Fog, 9 Drizzle, '
     '10 Showers, 11 Rain, 12 Heavy rain, 13 Thunderstorm, 14 Tropical storm, 15 Hurricane, 16 Hail, 17 Sandstorm.', None),
    ('time', 0x9ec99a0, WORLD, 'Time of Day',
     '1 to 24 sets the clock to that hour, then time keeps running. 0 = leave the clock alone.', None),
    ('start', 0x9eca390, START, None, None, 'Skip intro logos'),
]

# old strings by hash
T = 0x9eca400
STR = {}
for k in range(u32(T)):
    o = u64(T + 16 + 16 * k) - BASE
    s = u64(o + 8) - BASE
    b = bytearray()
    while mem.get(s, 0):
        b.append(mem[s]); s += 1
    STR[u32(T + 8 + 16 * k)] = bytes(b)

strings = {h: STR[h] for h in (0x248a128e, 0x5775c795, 0xa8b8f168, 0x3d2ec937, 0xdb978dfc, 0x6e7a6c27, 0x0efb93b8)}

container = alloc(0xC0)               # registration list object (and its inline storage)
counter = alloc(8)
rowlist = alloc(8 * (len(SPEC) + 1))
functab = alloc(24)
attrtab = alloc(0x120)
tabobj = alloc(48)
vals = [alloc(4, 4) for _ in SPEC]
descs = [alloc(80) for _ in SPEC]
recs = [alloc(104) for _ in SPEC]

# the record that uses a descriptor holds its address at +0x60
REC = {u64(a + 0x60) - BASE: a for a, n, o, p in ROWS if n == 104}
rows = []
for i, (kind, od, sec, title, text, group) in enumerate(SPEC):
    orec = REC[od]
    d = bytearray(rd(od, 80))
    struct.pack_into('<Q', d, 8, sec)
    if kind == 'fov':
        struct.pack_into('<I', d, 0x2c, 10)
    if kind in ('weather', 'time'):
        struct.pack_into('<I', d, 0x2c, 17 if kind == 'weather' else 24)
    key = u32(od + 0x10); dkey = u32(od + 0x14)
    strings[key] = title.encode() if title else STR[key]
    strings[dkey] = text.encode() if text else STR[dkey]
    put(descs[i], d)
    oval = u64(orec + 0x10) - BASE
    r = []
    for k in range(13):
        v = u64(orec + 8 * k)
        rva = v - BASE
        if v < BASE or v >= 0x10000000:
            r.append(v)
        elif orec <= rva < orec + 104:
            r.append(BASE + recs[i] + rva - orec)
        elif rva == oval:
            r.append(BASE + vals[i])
        elif rva == 0x9eca070:
            r.append(BASE + functab)
        elif rva == od:
            r.append(BASE + descs[i])
        else:
            r.append(BASE + GAME[rva])
    put(recs[i], q(*r))
    rows.append((kind, descs[i] + 0x10, key, vals[i], group, {'strength': 10, 'dm': 100, 'fov': 10, 'weather': 17, 'time': 24}.get(kind, 1)))

put(container, q(BASE + container + 0x20, BASE + container + 0x20))
put(rowlist, q(*[BASE + a for a in recs], 0))

cave = lambda a: a + CAVE_DELTA
game_fn = lambda a: GAME[a]
put(functab, q(BASE + cave(u64(0x9eca070) - BASE), BASE + cave(u64(0x9eca078) - BASE), BASE + game_fn(u64(0x9eca080) - BASE)))
for k in range(18):
    p, ofs = u64(0x9eca090 + 16 * k), u64(0x9eca098 + 16 * k)
    put(attrtab + 16 * k, q(BASE + GAME[p - BASE] if p else 0, ofs))
assert u64(0x9eca090 + 16 * 17) == 0 and u64(0x9eca090 + 16 * 16) != 0     # 17 entries and the terminator
t = bytearray(rd(0x9eca040, 48))
struct.pack_into('<Q', t, 0, BASE + GAME[u64(0x9eca040) - BASE])
put(tabobj, t)

# the string lookup: table {count, {hash, object}...}, object {vtable, char *}
vtable = alloc(64)
put(vtable, q(*[BASE + cave(u64(0x9ecada8 + 8 * i) - BASE) for i in range(8)]))
table = alloc(8 + 16 * len(strings))
put(table, q(len(strings)))
for n, (h, s) in enumerate(sorted(strings.items())):
    obj = alloc(16)
    text = alloc(len(s) + 1, 1)
    put(text, s + b'\0')
    put(obj, q(BASE + vtable, BASE + text))
    put(table + 8 + 16 * n, q(h, BASE + obj))

# code caves: same instructions, outside references re-aimed
DATA = {0x9eca400: table, 0x9eca090: attrtab, 0x9eca040: tabobj, 0x9eca060: tabobj + 0x20, 0x9eca058: tabobj + 0x18,
        0xe7c7010: counter, 0xe7c7200: container, 0xe7c7210: container + 0x10, 0xe7c7218: container + 0x18,
        0xe7c72c0: rowlist}


def relocate(src, code, dst, extra={}):
    lo, hi = src, src + len(code)
    b = bytearray(code)
    done = 0
    for x in md.disasm(code, src):
        done += x.size
        target = None
        branch = x.group(capstone.CS_GRP_JUMP) or x.group(capstone.CS_GRP_CALL)
        if branch and x.imm_size == 4:
            off, target = x.imm_offset, x.operands[0].imm
        elif 'rip' in x.op_str:                       # not disp_size: capstone reports 2 for 66-prefixed ones
            off, target = x.disp_offset, x.address + x.size + x.disp
            assert struct.unpack_from('<i', x.bytes, off)[0] == x.disp, hex(x.address)
        if target is None or lo <= target < hi:
            continue
        if target in extra:
            nt = extra[target]
        elif target in DATA:
            nt = DATA[target]
        elif target in GAME:
            nt = GAME[target]
        elif target == 0x1f6b348:
            nt = GAME[0x1f6b340] + 8
        else:
            raise SystemExit(f'cave {src:#x}: unmapped target {target:#x} at {x.address:#x} {x.mnemonic} {x.op_str}')
        end = dst + x.address - src + x.size
        struct.pack_into('<i', b, x.address - src + off, nt - end)
    assert done == len(code), ('cave not fully decoded', hex(src))
    return bytes(b)


writes = []      # (rva, expected original or None for "zero", new)
for a, n, o, p in ROWS:
    if a in (0x8f6954c, 0x8f6b880, 0x8f6b8d0, 0x8f6b954):
        nb = relocate(a, p, cave(a))
        cur = new.rd(cave(a), n)
        assert cur == bytes(n), ('cave space used', hex(cave(a)))
        writes.append((cave(a), bytes(n), nb))
assert len(writes) == 4

# hooks: jump/call into the caves
hooks = []
for old_site, kind, cave_old, size in ((0x1f6b340, 0xe9, 0x8f6b880, 8), (0x51d207e, 0xe8, 0x8f6b8d0, 7),
                                       (0x52bf070, 0xe8, 0x8f6b954, 5)):
    site = GAME[old_site]
    orig = new.rd(site, size)
    nb = bytes([kind]) + struct.pack('<i', cave(cave_old) - (site + 5)) + b'\x90' * (size - 5)
    hooks.append((site, orig, nb))
assert hooks[0][1] == old.rd(0x1f6b340, 8) and hooks[1][1] == old.rd(0x51d207e, 7)

# ---- third person FOV and Dismemberment: VI-Patch's caves (ZiZc3), re-aimed at this build
SRC = open(os.path.join(TOOLS, '..', '..', 'src', 'patches.h')).read()
UP = {}                              # gV (field of view) and gDM (dismemberment) of the upstream payload
for g in ('gV', 'gDM'):
    b = SRC[SRC.index(f'static const struct pline {g}[]'):]
    for a, n, o, p in re.findall(r'\{(0x[0-9a-f]+), (\d+), "([0-9a-f]+)", "([0-9a-f]+)"\}', b[:b.index('\n};')]):
        UP[int(a, 16)] = (int(n), bytes.fromhex(o), bytes.fromhex(p))
line = UP.__getitem__
FOV_MAP = {0xa7a363: 0x97c0b3, 0xa7a454: 0x97c1a8, 0xa7862c: 0x979c7c, 0x196c044: 0x173a364,
           0xe7bbb18: 0xe6d8238, 0xd826a14: 0xd742854, 0xd827360: 0xd7431a0, 0xd827368: 0xd7431a8,
           0x9ec9f00: D_FOV, 0xe7c7f80: S_FOV, 0x8f6bfa8: cave(0x8f6bfa8)}
feat = []
for a in (0x8f6a270, 0x8f6bfa8):
    n, o, p = line(a)
    nb = relocate(a, p, cave(a), FOV_MAP)
    if a == 0x8f6a270:                   # preset word = our zero block, same distance trick as upstream
        old_d, new_d = struct.pack('<i', 0x9ec9f08 - 0xe7c7f80), struct.pack('<i', D_FOV + 8 - S_FOV)
        assert nb.count(old_d) == 1
        nb = nb.replace(old_d, new_d)
    feat.append((cave(a), bytes(n), nb))
DM_CAVE = 0x8ec9600
n, o, p = line(0xe803000)
nb = relocate(0xe803000, p[:54], DM_CAVE, {0xe803038: DM_CH, 0x50f36da: 0x4fd01e0})
old_rbp, new_rbp = bytes.fromhex('488b8db0feffff'), bytes.fromhex('488b8d90feffff')   # the hit event: rbp-0x150 -> rbp-0x170
assert nb.count(old_rbp) == 1
feat.append((DM_CAVE, bytes(54), nb.replace(old_rbp, new_rbp)))
# ---- Weather and Time of Day: VI-Patch's request cave (ZiZc3), re-aimed. It runs on the game's own thread at the
# start of the weather update, and calls the game's "set weather" and "set clock" for what the payload asked.
RQ_WEATHER, RQ_TIME, RQ_CAVE = 0xE6E3B60, 0xE6E3B64, 0x8ecb000
up_rq = bytes.fromhex(re.search(r'\{0x8f69400, 331, "[0-9a-f]+", "([0-9a-f]+)"\}', SRC).group(1))
W_OLD = {0xd796a00: 0xd6b2440, 0xd796d10: 0xd6b2750, 0xd796d14: 0xd6b2754, 0xd796d2c: 0xd6b276c, 0xd796d30: 0xd6b2770,
         0xd796d34: 0xd6b2774, 0xd796d3c: 0xd6b277c, 0xd796d40: 0xd6b2780, 0xd796d44: 0xd6b2784, 0xd796d46: 0xd6b2786,
         0xd796d48: 0xd6b2788, 0xd796d4c: 0xd6b278c, 0xd796d68: 0xd6b27a8, 0xd796d70: 0xd6b27b0, 0xd796d78: 0xd6b27b8}
RQ_MAP = {0xe7c7f20: RQ_WEATHER, 0xe7c7f24: RQ_TIME, 0x14f2790: 0x14c3aa0, 0x537afd0: 0x5259190,
          0xae785d0: 0xadd0be0, 0x1050: 0x1040, 0x1000: 0xff0, 0x8f694f2: RQ_CAVE + 0xf2, **W_OLD}
body = relocate(0x8f69400, up_rq[:0xf2], RQ_CAVE, RQ_MAP)          # weather and time; the season block is left out
tail = up_rq[0x12f:0x140]                                            # restore registers and flags
assert tail[-1] == 0x9d
at = RQ_CAVE + len(body) + len(tail)
body += tail + b'\x0f\x84' + struct.pack('<i', 0x14cbc68 - (at + 6)) + b'\xe9' + struct.pack('<i', 0x14cb4db - (at + 11))
feat.append((RQ_CAVE, bytes(len(body)), body))
assert new.rd(0x14cb4d5, 6) == bytes.fromhex('0f848d070000')
wx_hooks = [(0x14cb4d5, new.rd(0x14cb4d5, 6), b'\xe9' + struct.pack('<i', RQ_CAVE - (0x14cb4d5 + 5)) + b'\x90')]
# ---- Freecam (SoftCastleCode, VI-Patch src/asm/freecam.asm), re-aimed: one cave, a pad hook and a camera hook. The
# camera frame offsets on the stack and the pad layout are the same in both builds.
FC_CAVE, FC_S = 0x8ec9700, 0xE6E3D00
fc_up = bytes.fromhex(re.search(r'\{0x8f6b000, 945, "[0-9a-f]+", "([0-9a-f]+)"\}', SRC).group(1))
FC_RANGES = ((0xe063630, 0x1000, 0xdf7fcb0), (0xe064d48, 8, 0xdf813c8), (0xd826970, 0x40, 0xd7427b0),
             (0xe3be220, 4, 0xe2da8a0), (0xe7c7e00, 0x80, FC_S), (0x840f87a, 1, 0x8386fda), (0xa79b53, 1, 0x97b8a3))
fc_map = {}
for x in md.disasm(fc_up, 0x8f6b000):
    t = None
    if (x.group(capstone.CS_GRP_JUMP) or x.group(capstone.CS_GRP_CALL)) and x.imm_size == 4:
        t = x.operands[0].imm
    elif 'rip' in x.op_str:
        t = x.address + x.size + x.disp
    if t is None or 0x8f6b000 <= t < 0x8f6b000 + len(fc_up):
        continue
    for lo, n, nlo in FC_RANGES:
        if lo <= t < lo + n:
            fc_map[t] = nlo + t - lo
fc_code = relocate(0x8f6b000, fc_up, FC_CAVE, fc_map)            # stops on any target outside FC_RANGES
feat.append((FC_CAVE, bytes(len(fc_code)), fc_code))
fc_hooks = []
for old_site, site, old_hook in ((0x840f873, 0x8386fd3, 'e988b7b5009090'), (0xa79b4c, 0x97b89c, 'e99a174f089090')):
    target = old_site + 5 + struct.unpack('<i', bytes.fromhex(old_hook)[1:5])[0]
    nb = b'\xe9' + struct.pack('<i', FC_CAVE + (target - 0x8f6b000) - (site + 5)) + b'\x90\x90'
    orig = new.rd(site, 7)
    assert orig[:3] == old.rd(old_site, 7)[:3]                   # same instruction, maybe another distance
    fc_hooks.append((site, orig, nb))
used = []
for a, o, nb in writes + feat:
    assert new.rd(a, len(nb)) == bytes(len(nb)) and a + len(nb) <= 0x8ecc000, ('cave space', hex(a))
    assert all(a + len(nb) <= x or y <= a for x, y in used), ('caves overlap', hex(a))
    used.append((a, a + len(nb)))
assert top <= S_FOV

fov_hooks = []
for old_site, site in ((0xa7a35b, 0x97c0ab), (0xa7a44c, 0x97c1a0), (0xa78625, 0x979c75), (0x196c03c, 0x173a35c)):
    n, o, p = line(old_site)
    orig = new.rd(site, n)
    assert orig == o if old_site != 0xa78625 else (orig[:2] == o[:2] and orig[-1] == o[-1]), hex(site)
    assert p[0] == 0xe9
    target = old_site + 5 + struct.unpack('<i', p[1:5])[0]
    fov_hooks.append((site, orig, b'\xe9' + struct.pack('<i', cave(target) - (site + 5)) + p[5:]))
n, o, p = line(0x50f36d2)
assert new.rd(0x4fd01d8, n) == o
dm_hooks = [(0x4fd01d8, o, b'\xe9' + struct.pack('<i', DM_CAVE - (0x4fd01d8 + 5)) + p[5:])]
n, o, p = line(0x50f3bb8)
assert new.rd(0x4fd06f5, n) == o
dm_hooks.append((0x4fd06f5, o, p))

with open(os.path.join(TOOLS, '..', 'menu.h'), 'w') as f:
    f.write('/* VI-PATCH settings tab for 01.003.001, made by gen_menu.py. */\n')
    f.write(f'#define MENU_AREA {AREA:#x}u\n#define MENU_LEN {top - AREA}u\n')
    f.write('static const uint8_t MENU_DATA[] = {' + ','.join(str(b) for b in out[:top - AREA]) + '};\n')
    f.write('struct mcode { uint32_t rva, n; const uint8_t *orig, *new_; };\n')
    arr = lambda name, b: f.write(f'static const uint8_t {name}[] = {{' + ','.join(map(str, b)) + '};\n')
    for i, (a, o, nb) in enumerate(writes + hooks):
        arr(f'mo{i}', o); arr(f'mn{i}', nb)
    f.write('static const struct mcode MENU_CODE[] = {  /* caves first, then the hooks into them */\n')
    for i, (a, o, nb) in enumerate(writes + hooks):
        f.write(f'  {{{a:#x}, {len(nb)}, mo{i}, mn{i}}},\n')
    f.write('};\n')
    f.write('enum { ROW_PATCH, ROW_START, ROW_VIVID, ROW_STRENGTH, ROW_DM, ROW_FOV, ROW_WEATHER, ROW_TIME, ROW_FREECAM, ROW_RADIO };\n')
    f.write('struct mrow { int kind; uint32_t title_rva, key, val_rva; const char *group; int max; };\n')
    f.write('static const struct mrow MENU_ROWS[] = {\n')
    kinds = {'patch': 'ROW_PATCH', 'start': 'ROW_START', 'vivid': 'ROW_VIVID', 'strength': 'ROW_STRENGTH', 'dm': 'ROW_DM', 'fov': 'ROW_FOV', 'weather': 'ROW_WEATHER', 'time': 'ROW_TIME', 'freecam': 'ROW_FREECAM', 'radio': 'ROW_RADIO'}
    for kind, title_rva, key, val, group, vmax in rows:
        g = f'"{group}"' if group else '0'
        f.write(f'  {{{kinds[kind]}, {title_rva:#x}, {key:#x}u, {val:#x}, {g}, {vmax}}},\n')
    f.write('};\n')
    f.write(f'#define S_FOV {S_FOV:#x}u\n#define DM_CH {DM_CH:#x}u\n')
    f.write(f'#define RQ_WEATHER {RQ_WEATHER:#x}u\n#define RQ_TIME {RQ_TIME:#x}u\n#define WX_TABLE 0xd6b2440u\n#define WX_NOW 0xd6b278cu\n#define FC_S {FC_S:#x}u\n')
    for i, (a, o, nb) in enumerate(feat):
        arr(f'fo{i}', o); arr(f'fn{i}', nb)
    f.write('static const struct mcode FEAT_CAVES[] = {\n')
    for i, (a, o, nb) in enumerate(feat):
        f.write(f'  {{{a:#x}, {len(nb)}, fo{i}, fn{i}}},\n')
    f.write('};\n')
    for var, name, lines in (('FOV_HOOKS', 'Third person FOV', fov_hooks), ('DM_HOOKS', 'Dismemberment', dm_hooks), ('WX_HOOKS', 'Weather and time', wx_hooks), ('FC_HOOKS', 'Freecam', fc_hooks)):
        f.write(f'static const struct pline {var}_L[] = {{\n')
        for a, o, nb in lines:
            f.write(f'  {{{a:#x}, {len(nb)}, "{o.hex()}", "{nb.hex()}"}},\n')
        f.write(f'}};\nstatic const struct pgroup {var} = {{"{name}", {len(lines)}, {var}_L}};\n')
print('menu data', top - AREA, 'bytes;', len(writes), 'caves;', len(hooks), 'hooks;', len(rows), 'rows;', len(strings), 'strings')
for a, o, nb in writes + hooks:
    print(' ', hex(a), len(nb))
print('feature caves', [(hex(a), len(nb)) for a, o, nb in feat], 'fov hooks', len(fov_hooks), 'dm hooks', len(dm_hooks))
