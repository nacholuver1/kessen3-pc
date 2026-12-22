"""Find code the Ghidra function list does not cover (vtable thunks, small leaf functions reached only through
pointers) and write the CSV with those functions added.

Usage: python -I tools/py/find_orphan_code.py <input_elf> <ghidra_code_csv> <out_merged_csv> [--code-end 0x456000]
           [--data-range 0x456000-0x5A5F00]

The recompiler takes every CSV row as a function with that exact extent (End exclusive), so an added row is sized
here, not by the recompiler.

Steps (Fable's conditions, Kessen III 2026-12-21, found by run 6: the vtable thunk `j X; lw a0,8(a0)` at 0x13ABF0
stopped a worker thread):
1. Gap segments: runs of non-zero words inside the code range that no CSV row covers.
2. Each segment is split after every `jr ra` / `j` plus its delay slot. A piece that is the target of a branch from an
   earlier piece of the same segment is merged into it (it is a continuation, not a function).
3. References into gaps: word-aligned values in the data range that point into a gap, and jal/j targets anywhere in code.
   Referenced addresses are proven entry points: a piece is split at each, and a referenced piece is always added.
4. A piece is added when it is referenced, or (heuristic) ends in `jr ra` or `j`, or starts with an `addiu sp,sp,-N`
   prologue AND ends in a terminator. `jr <other reg>` ends nothing by itself (dispatch/tail). A piece that would fall
   through into the next function is dropped unless referenced (reported).
5. Checks: every branch inside an added piece lands in the piece or on a known function start; counts are printed
   (referenced vs heuristic-only, dropped) for the plan file.
"""
import csv, struct, sys

CODE_LO = 0x100000
JR_RA = 0x03E00008


def main():
    elf_path, csv_path, out_path = sys.argv[1:4]
    code_end = 0x456000
    if '--code-end' in sys.argv:
        code_end = int(sys.argv[sys.argv.index('--code-end') + 1], 16)
    d_lo, d_hi = 0x456000, 0x5A5F00
    if '--data-range' in sys.argv:
        a, b = sys.argv[sys.argv.index('--data-range') + 1].split('-')
        d_lo, d_hi = int(a, 16), int(b, 16)
    elf = open(elf_path, 'rb').read()
    phoff = struct.unpack_from('<I', elf, 0x1C)[0]
    _, off, vaddr, _, filesz = struct.unpack_from('<5I', elf, phoff)    # the single PT_LOAD

    def w(a):
        assert vaddr <= a < vaddr + filesz, hex(a)
        return struct.unpack_from('<I', elf, off + a - vaddr)[0]

    header, rows = None, []
    for r in csv.reader(open(csv_path, newline='')):
        try:
            rows.append((int(r[1], 16), int(r[2], 16), r))
        except (ValueError, IndexError):
            header = r
    rows.sort(key=lambda x: x[0])
    starts = {s for s, _, _ in rows}
    gaps, cur = [], CODE_LO
    for s, e, _ in rows:
        if s > cur:
            gaps.append((cur, s))
        cur = max(cur, e)                       # End is exclusive in the CSV
    if cur < code_end:
        gaps.append((cur, code_end))
    segs = []
    for g0, g1 in gaps:
        g1 = min(g1, code_end)
        a, run = g0, None
        while a < g1:
            if w(a) != 0:
                run = a if run is None else run
            elif run is not None and (a + 4 >= g1 or w(a + 4) == 0):
                # two nop words in a row end a segment; a single nop is a delay slot inside code (keep the nop that
                # fills the delay slot of a jr/j ending the segment: Codex review 2026-12-21)
                segs.append((run, a + 4 if a - 4 >= run and (w(a - 4) == JR_RA or (w(a - 4) >> 26) == 2) else a))
                run = None
            a += 4
        if run is not None:
            e2 = g1
            while e2 - 4 > run and w(e2 - 4) == 0:
                e2 -= 4
            segs.append((run, e2))

    def in_seg(x):
        for a, b in segs:
            if a <= x < b:
                return (a, b)
        return None

    # 3. references into gaps
    refs = {}          # address -> set of kinds
    for a in range(d_lo, d_hi, 4):
        v = w(a)
        if v % 4 == 0 and CODE_LO <= v < code_end and in_seg(v):
            refs.setdefault(v, set()).add('data')
    for a in range(CODE_LO, code_end, 4):
        v = w(a)
        if (v >> 26) in (2, 3):
            t = ((v & 0x03FFFFFF) << 2) | (a & 0xF0000000)
            if CODE_LO <= t < code_end and in_seg(t):
                refs.setdefault(t, set()).add('jal/j')

    def branch_target(a):
        """Target of a conditional PC-relative branch at a, else None."""
        v = w(a)
        op = v >> 26
        isbr = op in (1, 4, 5, 6, 7, 20, 21, 22, 23) or (op == 0x11 and ((v >> 21) & 0x1F) in (8, 9)) \
            or (op == 0x12 and ((v >> 21) & 0x1F) in (8, 9))
        if not isbr:
            return None
        imm = v & 0xFFFF
        imm -= 0x10000 if imm & 0x8000 else 0
        return a + 4 + imm * 4

    def terminator(x):
        """True when the instruction at x (before its delay slot) ends a piece: jr ra or j."""
        v = w(x)
        return v == JR_RA or (v >> 26) == 2

    def is_jr_other(x):
        v = w(x)
        return (v & 0xFC1FFFFF) == 0x8 and v != JR_RA

    pieces = []        # (start, end, terminated)
    for a, b in segs:
        cuts, x = [], a
        while x < b:
            if terminator(x) or is_jr_other(x):
                cuts.append((x + 8, terminator(x)))
                x += 8
            else:
                x += 4
        bounds, prev = [], a
        for c, term in cuts:
            if c <= b and c > prev:
                bounds.append((prev, c, term))
                prev = c
        if prev < b:
            bounds.append((prev, b, False))
        # split at proven entry points inside a piece
        split = []
        for s, e, term in bounds:
            pts = sorted(r for r in refs if s < r < e)
            cuts2 = [s] + pts + [e]
            for i in range(len(cuts2) - 1):
                split.append((cuts2[i], cuts2[i + 1], term if i == len(cuts2) - 2 else True))
        # merge a piece that an earlier piece of the same segment branches to (unless it is referenced)
        merged = []
        for s, e, term in split:
            into = False
            if merged and s not in refs:
                for x in range(a, s, 4):
                    t = branch_target(x)
                    if t is not None and t == s:
                        into = True
                        break
            if into:
                ps, pe, pt = merged[-1]
                merged[-1] = (ps, e, term)
            else:
                merged.append((s, e, term))
        for s0, e0, t0 in merged:
            while s0 < e0 - 4 and w(s0) == 0:
                s0 += 4
            pieces.append((s0, e0, t0))

    added, n_ref, n_heur, dropped, heads = [], 0, 0, [], []
    all_added_starts = set()
    cand = []
    for s, e, term in pieces:
        end = e
        while end - 4 > s and w(end - 4) == 0:
            end -= 4
        if end < e and end - 4 >= s and terminator(end - 4):
            end += 4            # keep the nop delay slot of the closing jr ra / j
        last_ret = end >= s + 8 and (terminator(end - 8))
        referenced = s in refs
        prologue = (w(s) >> 16) == 0x27BD and (w(s) & 0x8000) != 0
        if referenced:
            cand.append((s, end, 'ref'))
        elif last_ret or (prologue and term and last_ret):
            cand.append((s, end, 'heur'))
        else:
            dropped.append((s, end))
            if prologue and e <= code_end:
                heads.append((s, e))
    # Fable condition d: every instruction must decode. A data block that looks like code has SPECIAL function codes
    # (or opcodes) the R5900 does not have; the recompiler would emit a throw that the C++ compiler rejects.
    special = {0, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 17, 18, 19, 20, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
               32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 54, 56, 58, 59, 60, 62, 63}
    badop = {0x13, 0x1D, 0x30, 0x34, 0x35}      # unused primary opcodes on the R5900 (no lwc3/ldc/...)

    def decodes(x):
        v = w(x)
        op = v >> 26
        if op == 0:
            return (v & 0x3F) in special
        return op not in badop

    undecodable = [c for c in cand if not all(decodes(x) for x in range(c[0], c[1], 4))]
    cand = [c for c in cand if c not in undecodable]
    all_added_starts = {s for s, _, _ in cand}
    known = starts | all_added_starts
    bad = []
    for s, end, kind in cand:
        assert s % 4 == 0 and CODE_LO <= s < code_end and s not in starts, hex(s)
        ok = True
        for x in range(s, end, 4):
            t = branch_target(x)
            if t is not None and not (s <= t < end or t in known):
                ok = False
        if not ok and kind == 'heur':
            bad.append((s, end))
            continue
        added.append((s, end, kind))
        n_ref += kind == 'ref'
        n_heur += kind == 'heur'

    out_rows = [r for _, _, r in rows]
    for s, end, kind in added:
        out_rows.append([f'orphan_{s:08x}', f'0x{s:08X}', f'0x{end:08X}', str(end - s)])
    # A piece that starts with a prologue and runs straight into a following orphan_/entry_ row is the head of one
    # function Ghidra cut in two (run 7: 0x13AC00 falls into entry_0013ac30). Replace both rows by one row.
    by_start = {int(r[1], 16): r for r in out_rows}
    merged_heads = 0
    for s, e in heads:
        nxt = min((a for a in by_start if a >= e), default=None)     # next row; only nop padding may lie between
        f = by_start[nxt] if nxt is not None and all(w(x) == 0 for x in range(e, nxt, 4)) else None
        if f is not None and (f[0].startswith('orphan_') or f[0].startswith('entry_')) and s not in by_start:
            fe = int(f[2], 16)
            out_rows.remove(f)
            del by_start[nxt]
            row = [f'orphan_{s:08x}', f'0x{s:08X}', f'0x{fe:08X}', str(fe - s)]
            out_rows.append(row)
            by_start[s] = row
            merged_heads += 1
            print(f'  merged head {s:#x} with {f[0]} -> [{s:#x}, {fe:#x})')
    out_rows.sort(key=lambda r: int(r[1], 16))
    with open(out_path, 'w', newline='') as f:
        wr = csv.writer(f)
        if header:
            wr.writerow(header)
        wr.writerows(out_rows)
    print(f'{len(segs)} gap segments, {len(pieces)} pieces; references into gaps: {len(refs)} '
          f'(data {sum("data" in k for k in refs.values())}, jal/j {sum("jal/j" in k for k in refs.values())})')
    print(f'added {len(added)}: referenced {n_ref}, heuristic-only {n_heur}; dropped (fall-through/no terminator) {len(dropped)}; '
          f'dropped (branch leaves piece) {len(bad)}; '
          f'dropped (does not decode) {len(undecodable)}: {[hex(c[0]) for c in undecodable]}')
    unref = [hex(r) for r in refs if r not in all_added_starts]
    print('referenced addresses NOT added:', unref[:10])
    print('0x13ABF0 added:', 0x13ABF0 in all_added_starts, 'referenced:', 0x13ABF0 in refs)
    print(f'merged CSV: {len(out_rows)} rows -> {out_path}')


main()
