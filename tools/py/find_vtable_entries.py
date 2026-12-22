#!/usr/bin/env python3
"""Find function starts that are only reachable through data pointers (vtables) and split the analysis rows.

Reads the game ELF and the analysis csv (Name,Start,End,Size), looks for 4-byte data words that point into code at an
address that is not a row start and that have a neighbouring data word (+-4/+-8) that IS a row start (= vtable context).
Candidates are classified by their first instructions; accepted ones become row starts: the containing row is trimmed
and a FUN_ row is added (orphans get a row with an end computed by a forward-branch-aware walk).
Usage: find_vtable_entries.py --elf ELF --csv IN.csv --out OUT.csv --report REPORT.txt [--accept 0xADDR ...] [--reject 0xADDR ...]
The end state is asserted. Local analysis aid (game data stays in game/, work/)."""
import argparse, struct, sys

LO, HI = 0x100000, 0x4481A8
JR_RA = 0x03E00008

def load_elf(p):
    d = open(p, "rb").read()
    phoff = struct.unpack_from("<I", d, 0x1c)[0]; n = struct.unpack_from("<H", d, 0x2c)[0]
    seg = []
    for i in range(n):
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from("<8I", d, phoff + 32 * i)
        if t == 1: seg.append((va, off, fs))
    return d, seg

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", required=True); ap.add_argument("--csv", required=True)
    ap.add_argument("--out", required=True); ap.add_argument("--report", required=True)
    ap.add_argument("--accept", nargs="*", default=[]); ap.add_argument("--reject", nargs="*", default=[])
    a = ap.parse_args()
    d, seg = load_elf(a.elf)
    def w(va):
        for v, o, fs in seg:
            if v <= va < v + fs and va + 4 <= v + fs: return struct.unpack_from("<I", d, o + va - v)[0]
        return None
    lines = open(a.csv).read().split("\n")
    rows = []
    for l in lines:
        f = l.split(",")
        if len(f) == 4 and f[1].startswith("0x"): rows.append([f[0], int(f[1], 16), int(f[2], 16)])
    starts = {r[1] for r in rows}
    cand = {}
    for va, off, fs in seg:
        for ad in range(max(va, HI) if va < HI else va, va + fs - 3, 4):   # data after the code range only
            v = struct.unpack_from("<I", d, off + ad - va)[0]
            if LO <= v < HI and v % 4 == 0 and v not in starts:
                near = [w(ad + k) for k in (-8, -4, 4, 8)]
                if any(x in starts for x in near if x is not None):
                    cand.setdefault(v, []).append(ad)
    forced_a = {int(x, 16) for x in a.accept}; forced_r = {int(x, 16) for x in a.reject}
    for v in forced_a: assert LO <= v < HI and v % 4 == 0 and w(v) is not None, "bad forced address %x" % v
    def term(x): return x is not None and (x >> 26 == 2 or (x >> 26 == 0 and (x & 0x3F) == 8))   # j / jr
    def after_terminator(v):
        k = v - 4
        while w(k) == 0 and k > LO: k -= 4
        # a j/jr at k is a boundary only when its delay slot (k+4) lies before v; if k is itself the delay slot, k-4 is the j/jr
        return (term(w(k)) and k + 4 < v) or term(w(k - 4))
    for v in forced_a: cand.setdefault(v, [0]) if v not in starts else None   # data pointers with no known-start neighbour
    acc, rep = [], []
    for v in sorted(cand):
        first = w(v)
        if v in forced_r: disp = "REJECT(forced)"
        elif v in forced_a: disp = "ACCEPT(forced)"
        elif first is None: disp = "REJECT(unmapped)"
        elif first == 0: disp = "REJECT(first instruction nop)"
        elif not after_terminator(v): disp = "REJECT(no j/jr before it: label inside a function)"
        else: disp = "ACCEPT"
        if disp.startswith("ACCEPT"): acc.append(v)
        rep.append("%s %s refs=%s first=0x%08x" % (hex(v), disp, ",".join(hex(x) for x in cand[v][:3]), first or 0))
    # split
    newrows = []; made = set()
    for r in rows:
        inside = sorted(v for v in acc if r[1] < v < r[2])
        if inside:
            pts = [r[1]] + inside + [r[2]]
            newrows.append([r[0], pts[0], pts[1]])
            for i in range(1, len(pts) - 1):
                if pts[i] in made: print("note: %x already generated from another overlapping row" % pts[i])
                made.add(pts[i]); newrows.append(["FUN_%08x" % pts[i], pts[i], pts[i + 1]])
        else:
            newrows.append(r)
    have = {r[1] for r in newrows}
    def branch_target(pc, ins):
        op = ins >> 26; rs = (ins >> 21) & 31
        imm = ins & 0xFFFF; imm = imm - 0x10000 if imm & 0x8000 else imm
        if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17) or op == 1 and ((ins >> 16) & 31) in (0, 1, 2, 3, 0x10, 0x11, 0x12, 0x13) \
           or op in (0x10, 0x11, 0x12) and rs == 8:
            return pc + 4 + imm * 4
        return None
    sts0 = {r[1] for r in newrows}
    for v in acc:
        if v in have: continue
        mx, pc, done = v, v, False
        while pc < HI:
            ins = w(pc)
            assert ins is not None, "orphan %x runs into unmapped memory at %x" % (v, pc)
            t = branch_target(pc, ins)
            if t is not None and t > mx: mx = t
            if (ins == JR_RA or ins >> 26 == 2) and pc >= mx:
                assert w(pc + 4) is not None, "orphan %x: delay slot unmapped" % v
                pc += 8; done = True; break   # terminator + delay slot
            pc += 4
        assert done and pc <= HI, "orphan %x: no terminator inside the code range" % v
        nxt = min((x for x in sts0 if x > v), default=HI)
        if pc > nxt: print("WARN orphan %x ends at %x, overlapping the row chunk that starts at %x (tolerated: overlapping chunks already exist and built/booted)" % (v, pc, nxt))
        newrows.append(["FUN_%08x" % v, v, pc]); print("orphan row", hex(v), "end", hex(pc))
    # assert the end state
    sts = {r[1] for r in newrows}
    dup = [r[0] for r in newrows if r[0].startswith("FUN_") and sum(1 for q in newrows if q[1] == r[1] and q[0] == r[0]) > 1]
    if dup: print("WARN duplicate generated rows (same name/start):", sorted(set(dup))[:10])
    assert all(v in sts for v in acc), "accepted start missing"
    for v in acc:
        for r in newrows:
            assert not (r[1] < v < r[2]), "row %s still contains %x" % (r[0], v)
    for r in newrows:
        if r[2] in acc:   # a row trimmed at an accepted start: warn if it falls through into it (such rows were chunks already)
            k = r[2] - 4
            while w(k) == 0 and k > r[1]: k -= 4
            if not ((term(w(k)) and k + 4 < r[2]) or term(w(k - 4))):
                print("WARN trimmed row %s ends without terminator (falls through to %x)" % (r[0], r[2]))
    out = ["Name,Start,End,Size"] if False else None
    keep = [l for l in lines if not (len(l.split(",")) == 4 and l.split(",")[1].startswith("0x"))]
    hdr = [l for l in lines if l.startswith("Name,")]
    body = ["%s,0x%08X,0x%08X,%d" % (n, s, e, e - s) for n, s, e in newrows]
    open(a.out, "w", newline="").write("\n".join(hdr + body) + "\n")
    open(a.report, "w").write("\n".join(rep) + "\n")
    print(len(cand), "candidates,", len(acc), "accepted; report", a.report)
main()
