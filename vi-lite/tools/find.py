"""Map an RVA from 01.002.001 to 01.003.001 by a masked instruction signature."""
import re, sys
import capstone
from elf import Elf

old, new = Elf('01.002.001'), Elf('01.003.001')
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True

TXT_OFF = new.seg[0][1]
TXT = new.b[TXT_OFF:TXT_OFF + new.seg[0][2]]


def stream(va):
    """Instructions around va (an instruction start or inside one)."""
    best = None
    for back in range(160, 40, -1):
        ins = list(md.disasm(old.rd(va - back, back + 160), va - back))
        for k, i in enumerate(ins):
            if i.address <= va < i.address + i.size and k >= 8:
                if i.address == va:
                    return ins, k
                # mid-instruction site: take the decoding most start points agree on
                best = best or {}
                best.setdefault((i.address, i.size), [0, ins, k])[0] += 1
    if not best:
        raise ValueError('no instruction boundary')
    _, ins, k = max(best.values(), key=lambda v: v[0])
    return ins, k


def pattern(i, loose):
    b = bytearray(i.bytes)
    wild = set()
    for off, size in ((i.disp_offset, i.disp_size), (i.imm_offset, i.imm_size)):
        if not size:
            continue
        rip = b'rip' in i.op_str.encode()
        branch = i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL)
        if size == 4 and (rip or branch or loose) or (size == 1 and branch):
            wild.update(range(off, off + size))
    return b''.join(b'.' if k in wild else re.escape(bytes([b[k]])) for k in range(len(b)))


def find(va, loose=False):
    ins, k = stream(va)
    inner = va - ins[k].address
    for width in (3, 5, 8, 12, 18, 26, 36):
        for before, after in ((width, width), (0, 2 * width), (2 * width, 0)):
            part = ins[max(0, k - before):k + after + 1]
            lead = sum(len(x.bytes) for x in ins[max(0, k - before):k])
            rx = re.compile(b''.join(pattern(x, loose) for x in part), re.S)
            hits = []
            for m in rx.finditer(TXT):
                hits.append(m.start() + lead + inner)
                if len(hits) > 1:
                    break
            if len(hits) == 1:
                return hits[0], f'w{width}/{before}/{after}' + (' loose' if loose else '')
    if not loose:
        return find(va, True)
    return None, 'not found'


def show(e, va, n=6, back=0):
    for i in list(md.disasm(e.rd(va - back, 100), va - back))[:n]:
        print(f'      {i.address:#x}: {i.mnemonic} {i.op_str}   [{i.bytes.hex()}]')


if __name__ == '__main__':
    for a in sys.argv[1:]:
        va = int(a, 16)
        try:
            hit, how = find(va)
        except ValueError as e:
            hit, how = None, str(e)
        print(hex(va), '->', hex(hit) if hit is not None else None, how)
        print('    old'); show(old, va, 3)
        if hit is not None:
            print('    new'); show(new, hit, 3)
