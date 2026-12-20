import re, struct, os
S = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'patches.h')).read()
_b = S[S.index('static const struct pline g_names[]'):]; _b = _b[:_b.index('\n};')]
ROWS = [(int(a, 16), int(n), bytes.fromhex(o), bytes.fromhex(p)) for a, n, o, p in
        re.findall(r'\{(0x[0-9a-f]+), (\d+), "([0-9a-f]+)", "([0-9a-f]+)"\}', _b)]
