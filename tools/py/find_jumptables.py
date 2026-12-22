"""Static jump-table finder for Metrowerks/MIPS PS2 executables.

Usage: python -I tools/py/find_jumptables.py <elf> <ghidra_csv> <out_dir> [--name PREFIX] [--text-hi 0xADDR] [--skip-range 0xLO-0xHI]

Finds every `jr rs` (rs != ra) and `jalr rd,rs` (rs != ra) in the code range and recovers the table of the
switch idiom
    sltiu t,idx,N ; beq t,zero,default ; lui a,hi ; sll b,idx,2 ; addiu a,a,lo ; addu c,b,a ; lw r,off(c) ; jr r
(lui folded into the lw offset, moves and a spilled index are followed). Table address = hi + lo + off; the entry
count N comes from the sltiu/slti bound on the unshifted index.

Outputs (out_dir):
  PREFIX_jumptables.toml            accepted tables: bounded, every entry a 4-aligned code address that the Ghidra CSV
                                    knows as a row start (function or label) or that lies inside the jr's own function
  PREFIX_jumptables_heuristic.toml  uncertain tables: no bound (extent = run of code pointers, clipped at the next
                                    table), or an entry outside any known row
  PREFIX_jumptables.json            per-site result (status, table, N, targets, reason) and the statistics
Schema: [jump_tables] / [[jump_tables.table]] address, base_register, entries = [{ index, target }]
(ps2xRecomp/src/lib/config_manager.cpp). Our own code, GPL-3.0 with the project.
"""
import bisect, csv, json, os, struct, sys


def sx16(x):
    return x - 0x10000 if x & 0x8000 else x


class Img:
    def __init__(self, path):
        self.e = open(path, 'rb').read()
        po = struct.unpack_from('<I', self.e, 0x1C)[0]
        pn = struct.unpack_from('<H', self.e, 0x2C)[0]
        segs = [struct.unpack_from('<8I', self.e, po + i * 32) for i in range(pn)]
        self.segs = [s for s in segs if s[0] == 1]
        assert self.segs, 'no PT_LOAD segment'

    def word(self, v):
        for _, o, va, _, fs, _, _, _ in self.segs:
            if va <= v and v + 4 <= va + fs:
                return struct.unpack_from('<I', self.e, o + v - va)[0]
        return None


def is_move(w):
    return (w >> 26) == 0 and (w & 63) in (0x21, 0x2D, 0x25) and ((w >> 16) & 31) == 0


def writer(w):
    """Destination GPR of an instruction, or None (what the backward scan needs)."""
    op = w >> 26
    rt, rd = (w >> 16) & 31, (w >> 11) & 31
    if op == 0:
        f = w & 63
        if f in (0x08, 0x0C, 0x0D, 0x0F, 0x18, 0x19, 0x1A, 0x1B, 0x11, 0x13):
            return None
        return rd
    if 0x08 <= op <= 0x0F or op in (0x18, 0x19, 0x1A, 0x1B, 0x1E, 0x37) or 0x20 <= op <= 0x27:
        return rt
    if op == 3:
        return 31
    if op in (0x11, 0x12) and ((w >> 21) & 31) in (0, 2):      # mfc1/cfc1, mfc2/cfc2
        return rt
    if op == 0x1C and (w & 63) in (0x12, 0x10, 0x00, 0x04, 0x28, 0x29):
        return rd
    return None


def find_writer(img, pos, reg, limit=160):
    a = pos - 4
    for _ in range(limit):
        w = img.word(a)
        if w is None:
            return None
        if writer(w) == reg:
            return a
        a -= 4
    return None


def evaluate(img, pos, reg, depth=0):
    """Constant value of reg just before pos (lui/addiu/ori/move chains), else None."""
    if reg == 0:
        return 0
    if depth > 6:
        return None
    a = find_writer(img, pos, reg, 40)
    if a is None:
        return None
    w = img.word(a)
    op, rs, imm = w >> 26, (w >> 21) & 31, w & 0xFFFF
    if op == 0x0F:
        return (imm << 16) & 0xFFFFFFFF
    if op in (0x09, 0x19):
        v = evaluate(img, a, rs, depth + 1)
        return None if v is None else (v + sx16(imm)) & 0xFFFFFFFF
    if op == 0x0D:
        v = evaluate(img, a, rs, depth + 1)
        return None if v is None else v | imm
    if is_move(w):
        return evaluate(img, a, rs, depth + 1)
    return None


def origin(img, reg, pos):
    """Identity of the value in reg before pos: the defining instruction, through moves; a stack reload is its slot."""
    for _ in range(5):
        a = find_writer(img, pos, reg, 80)
        if a is None:
            return None
        w = img.word(a)
        if is_move(w):
            reg, pos = (w >> 21) & 31, a
            continue
        if (w >> 26) == 0x23 and ((w >> 21) & 31) == 29:
            return ('slot', sx16(w & 0xFFFF))
        return ('def', a)
    return None


def find_bound(img, sll_pos, idx):
    target = origin(img, idx, sll_pos)
    if target is None:
        return None
    a = sll_pos - 4
    for _ in range(300):
        wb = img.word(a)
        if wb is None:
            return None
        if (wb >> 26) in (0x0A, 0x0B) and origin(img, (wb >> 21) & 31, a) == target:
            n = wb & 0xFFFF
            return None if n & 0x8000 else n
        a -= 4
    return None


def recover(img, j, text_lo, text_hi):
    """Table for the jr/jalr at j: dict with status resolved / unbounded / unresolved."""
    res = {'site': j, 'status': 'unresolved', 'reason': ''}
    w = img.word(j)
    r = (w >> 21) & 31
    a_lw = find_writer(img, j, r, 12)
    if a_lw is None:
        res['reason'] = 'no writer of the target register nearby'
        return res
    wl = img.word(a_lw)
    if (wl >> 26) not in (0x23, 0x27):
        res['reason'] = 'target register not loaded by lw'
        return res
    c, off = (wl >> 21) & 31, sx16(wl & 0xFFFF)
    a_add = find_writer(img, a_lw, c, 12)
    if a_add is None:
        res['reason'] = 'no writer of the lw base'
        return res
    wa = img.word(a_add)
    if not ((wa >> 26) == 0 and (wa & 63) in (0x21, 0x2D)):
        res['reason'] = 'lw base not set by addu'
        return res
    x, y = (wa >> 21) & 31, (wa >> 16) & 31
    sll_pos = idx = base_val = None
    for s, t in ((x, y), (y, x)):
        a_s = find_writer(img, a_add, s, 60)
        if a_s is None:
            continue
        ws = img.word(a_s)
        if (ws >> 26) == 0 and (ws & 63) == 0 and ((ws >> 6) & 31) == 2 and ((ws >> 11) & 31) == s:
            tv = evaluate(img, a_add, t)
            if tv is not None:
                sll_pos, idx, base_val = a_s, (ws >> 16) & 31, tv
                break
    if sll_pos is None:
        res['reason'] = 'no sll-by-2 + constant base pair feeding the addu'
        return res
    table = (base_val + off) & 0xFFFFFFFF
    res['table'] = table
    n = find_bound(img, sll_pos, idx)
    targets = []

    def ok(t):
        return t is not None and text_lo <= t < text_hi and not (t & 3)
    if n is not None and 0 < n <= 1000:
        res['bound'] = n
        for i in range(n):
            tw = img.word(table + 4 * i)
            if not ok(tw):
                res['reason'] = f'entry {i} is not a code address'
                return res
            targets.append(tw)
        res['status'], res['targets'] = 'resolved', targets
        return res
    i = 0
    while i < 1000 and ok(img.word(table + 4 * i)):
        targets.append(img.word(table + 4 * i))
        i += 1
    res['reason'] = 'no sltiu/slti bound'
    res['status'], res['targets'] = 'unbounded', targets
    return res


def main():
    args = sys.argv[1:]
    name, text_hi = 'k3', None
    skips = []
    if '--name' in args:
        k = args.index('--name'); name = args[k + 1]; del args[k:k + 2]
    while '--skip-range' in args:   # data between code islands (Kessen III: 0x456000-0x5A5F00)
        k = args.index('--skip-range'); lo, hi = args[k + 1].split('-'); skips.append((int(lo, 0), int(hi, 0))); del args[k:k + 2]
    if '--text-hi' in args:
        k = args.index('--text-hi'); text_hi = int(args[k + 1], 0); del args[k:k + 2]
    elf, csvp, out = args
    os.makedirs(out, exist_ok=True)
    img = Img(elf)
    text_lo = min(s[2] for s in img.segs)
    with open(csvp, newline='') as f:
        rd = list(csv.reader(f))
    assert rd[0] == ['Name', 'Start', 'End', 'Size'], f'unexpected CSV header {rd[0]}'
    rows = sorted((int(r[1], 16), int(r[2], 16), r[0]) for r in rd[1:] if r)
    if text_hi is None:      # code ends at the page after the last function row of the first 0x370000 bytes
        code = [e for s, e, n in rows if n.startswith('FUN_') and s < text_lo + 0x370000]
        text_hi = (max(code) + 0xFFF) & ~0xFFF
    starts = [r[0] for r in rows]
    rowstarts = set(starts)

    def fun_of(addr):
        i = bisect.bisect_right(starts, addr) - 1
        best = None
        for k in range(i, max(i - 600, -1), -1):          # rows nest: take the widest cover
            if addr < rows[k][1] and (best is None or rows[k][1] - rows[k][0] > best[1] - best[0]):
                best = rows[k]
        return best

    sites, kinds = [], {}
    for a in range(text_lo, text_hi, 4):
        if any(lo <= a < hi for lo, hi in skips):
            continue
        w = img.word(a)
        if (w & 0xFC1FFFFF) == 8 and ((w >> 21) & 31) != 31:
            sites.append(a); kinds[a] = 'jr'
        elif (w >> 26) == 0 and (w & 63) == 9 and ((w >> 16) & 31) == 0 and ((w >> 21) & 31) != 31:
            sites.append(a); kinds[a] = 'jalr'
    results = [recover(img, a, text_lo, text_hi) for a in sites]
    for r in results:
        r['kind'] = kinds[r['site']]
    tabs = sorted({r['table'] for r in results if r['status'] in ('resolved', 'unbounded')})
    for r in results:
        if r['status'] == 'unbounded':                     # clip at the next table
            nxt = [t for t in tabs if t > r['table']]
            if nxt:
                r['targets'] = r['targets'][:max(0, (nxt[0] - r['table']) // 4)]
            if not r['targets']:
                r['status'], r['reason'] = 'unresolved', 'no code pointers at the table address'
    reasons = {}
    for r in results:
        if r['status'] in ('resolved', 'unbounded'):
            fn = fun_of(r['site'])
            bad = [t for t in r['targets'] if not (t in rowstarts or (fn is not None and fun_of(t) == fn))]
            r['target_outside_known_rows'] = len(bad)
            if r['status'] == 'resolved' and bad:
                r['status'], r['reason'] = 'heuristic', f'{len(bad)} entries not at a known row start nor inside the site function'
    # tables: the same address from several sites; keep the longest accepted, and a site that disagrees on length
    acc, heur = {}, {}
    for r in results:
        if r['status'] == 'resolved':
            old = acc.get(r['table'])
            if old is None or len(r['targets']) > len(old):
                acc[r['table']] = r['targets']
        elif r['status'] in ('heuristic', 'unbounded'):
            old = heur.get(r['table'])
            if old is None or len(r['targets']) > len(old):
                heur[r['table']] = r['targets']
    for t in list(heur):
        if t in acc:
            del heur[t]                                     # an accepted declaration wins
    # accepted tables must not overlap each other
    spans = sorted((t, t + 4 * len(v)) for t, v in acc.items())
    for (a0, a1), (b0, b1) in zip(spans, spans[1:]):
        assert a1 <= b0, f'accepted tables overlap: {a0:#x}-{a1:#x} and {b0:#x}'
    stats = {
        'code_range': [hex(text_lo), hex(text_hi)],
        'jr_non_ra_sites': sum(1 for a in sites if kinds[a] == 'jr'),
        'jalr_non_ra_sites': sum(1 for a in sites if kinds[a] == 'jalr'),
        'sites_resolved': sum(1 for r in results if r['status'] == 'resolved'),
        'sites_heuristic_or_unbounded': sum(1 for r in results if r['status'] in ('heuristic', 'unbounded')),
        'sites_unresolved': sum(1 for r in results if r['status'] == 'unresolved'),
        'tables_accepted': len(acc), 'entries_accepted': sum(len(v) for v in acc.values()),
        'tables_heuristic': len(heur), 'entries_heuristic': sum(len(v) for v in heur.values()),
    }
    why = {}
    for r in results:
        if r['status'] != 'resolved':
            key = (r['kind'], r['status'], r['reason'].split(':')[0])
            why[' | '.join(key)] = why.get(' | '.join(key), 0) + 1
    stats['not_accepted_by_reason'] = why
    json.dump({'stats': stats, 'sites': [{k: (hex(v) if k in ('site', 'table') else [hex(t) for t in v] if k == 'targets' else v)
                                          for k, v in r.items()} for r in results]},
              open(os.path.join(out, f'{name}_jumptables.json'), 'w'), indent=1)
    for fname, d, what in ((f'{name}_jumptables.toml', acc, 'bounded switches, every entry at a known row'),
                           (f'{name}_jumptables_heuristic.toml', heur, 'UNCERTAIN: unbounded extent or entries outside known rows')):
        with open(os.path.join(out, fname), 'w', newline='\n') as f:
            f.write(f'# jump tables found by tools/py/find_jumptables.py ({what})\n[jump_tables]\n')
            for tab in sorted(d):
                f.write(f'[[jump_tables.table]]\naddress = "0x{tab:08X}"\nbase_register = 0\nentries = [\n')
                for i, t in enumerate(d[tab]):
                    f.write(f'  {{ index = {i}, target = "0x{t:08X}" }},\n')
                f.write(']\n')
    print(json.dumps(stats, indent=1))


if __name__ == '__main__':
    main()
