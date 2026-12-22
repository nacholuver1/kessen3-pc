"""Recompile the game's own copies of bound library functions as an "audit" set (phase 1 of
docs/plan.md).

Usage: python -I tools/py/make_audit_set.py

The resident config binds some of the game's library functions to host handlers (HLE), so their
game code is never recompiled. pow/fabs showed that a handler can disagree with the game's copy
(wrong ABI). This set recompiles the game's copies under the prefix `audit_` with its own register
function, `k3RegisterAudit`, which `--selftest` calls on a private table: the game's function table
is never touched. The self-test then calls the host handler and the game's copy with the same
inputs and compares registers and memory.

Reads work/recomp/k3_recomp.toml (bound names) and game/analysis/k3_ghidra.code.csv (rows).
Writes game/analysis/audit/audit.csv, work/audit/audit.toml and generated/audit/.
Game-derived output: all of it stays in gitignored folders.
"""
import csv, os, shutil, subprocess, sys, tomllib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace(os.sep, '/')
RECOMP = ROOT + '/out/ps2recomp/ps2xRecomp/Release/ps2_recomp.exe'
ELF = ROOT + '/game/analysis/SLUS_211.19.elf'

# Functions whose host handler can be compared with the game's copy by calling both: no hardware,
# no kernel state, inputs and outputs in registers and memory. The heap (malloc family) is bound
# as a whole and keeps state, so it is checked by other means.
AUDITED = [
    'memchr', 'memcmp', 'memcpy', 'memmove', 'memset', 'memclr',
    'strcat', 'strcmp', 'strcpy', 'strlen', 'strncpy',
    '__divdi3', 'rand', 'sprintf', '_mbtowc_r',
    '__ieee754_rem_pio2f', '__kernel_cosf', '__kernel_sinf', '_sceVu0ecossin',
]
AUDITED_PREFIXES = ('sceVu0',)
# Bound, but not auditable this way (reason).
EXCLUDED = {}


def write_addr_table(cfg):
    """app/k3_audit_addrs.inc: name -> address of every library function this game's config binds (stubs) or unbinds
    (analysis/recomp_overrides.json), for --selftest and the HLE audit (app/k3_symbols.cpp). Names only come from the config."""
    import json
    names = {}
    for s in cfg['stubs']:
        name, _, addr = s.partition('@')
        if addr:
            names[name] = int(addr, 16)
    for u in json.load(open(ROOT + '/analysis/recomp_overrides.json'))['unbind']:
        name, _, addr = u['entry'].partition('@')
        names[name] = int(addr, 16)
    lines = ['// Written by tools/py/make_audit_set.py from work/recomp/k3_recomp.toml and analysis/recomp_overrides.json. Do not edit.\n']
    lines += ['{"%s", 0x%08Xu},\n' % (n, a) for n, a in sorted(names.items()) if n in AUDITED or n.startswith(AUDITED_PREFIXES) or n in ('pow', 'fabs')]
    path = ROOT + '/app/k3_audit_addrs.inc'
    with open(path, 'w', newline='\n') as f:
        f.write(''.join(lines))
    assert len(lines) > 1 and any('"sceVu0MulMatrix"' in l for l in lines), 'address table lost its entries'
    print('app/k3_audit_addrs.inc: %d names' % (len(lines) - 1))


def main():
    cfg = tomllib.load(open(ROOT + '/work/recomp/k3_recomp.toml', 'rb'))['general']
    write_addr_table(cfg)
    bound = {}
    for s in cfg['stubs']:
        name, _, addr = s.partition('@')
        if addr and name not in EXCLUDED and (name in AUDITED or name.startswith(AUDITED_PREFIXES)):
            bound[int(addr, 16)] = name
    with open(ROOT + '/game/analysis/k3_ghidra.code.csv', newline='') as f:
        rows = list(csv.reader(f))
    header, rows = rows[0], [r for r in rows[1:] if r]
    by_start = {}
    for r in rows:
        by_start.setdefault(int(r[1], 16), r)
    keep, missing = [], []
    # Bound functions the Ghidra export has no row for (the recompiler never generated them): a row is made from the
    # address to the next row or bound function, but only when no existing row covers the address (else: missing, as before).
    starts = sorted(set(by_start) | set(bound))
    for addr, name in sorted(bound.items()):
        if addr in by_start:
            continue
        covered = any(int(r[1], 16) < addr < int(r[2], 16) for r in rows)
        nxt = [x for x in starts if x > addr]
        if not covered and nxt:
            by_start[addr] = ['game_' + name, '0x%08X' % addr, '0x%08X' % nxt[0], str(nxt[0] - addr)]
            print('synthesised row for %s@0x%08X (end 0x%08X)' % (name, addr, nxt[0]))
    for addr, name in sorted(bound.items()):
        r = by_start.get(addr)
        if r is None:
            missing.append(f'{name}@0x{addr:08X}')
            continue
        # A plain library name would make the recompiler bind it to the HLE again (46 "stubs",
        # 0 recompiled): the row name must not match.
        keep.append([f'game_{name}', r[1], r[2], r[3]])
    if missing:
        print('no row for: ' + ', '.join(missing))
    ana, work, out = ROOT + '/game/analysis/audit', ROOT + '/work/audit', ROOT + '/generated/audit'
    os.makedirs(ana, exist_ok=True)
    os.makedirs(work, exist_ok=True)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    with open(ana + '/audit.csv', 'w', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(header)
        w.writerows(keep)
    with open(work + '/audit.toml', 'w', newline='\n') as f:
        f.write(f'''# Kessen III audit set: generated by tools/py/make_audit_set.py
[general]
input = "{ELF}"
ghidra_output = "{ana}/audit.csv"
output = "{out}/"
single_file_output = false
patch_syscalls = false
patch_cop0 = true
patch_cache = true
symbol_prefix = "audit_"
table_register_function = "k3RegisterAudit"
guest_abi = true
guest_set_id = "audit"
stubs = []
skip = []

[patches]
instructions = []
''')
    with open(work + '/recomp.log', 'wb') as log:
        rc = subprocess.call([RECOMP, work + '/audit.toml'], cwd=out, stdout=log, stderr=subprocess.STDOUT)
    text = open(work + '/recomp.log', 'rb').read().decode('utf-8', 'replace')
    ok = (rc == 0 and 'Unhandled instructions: 0' in text and 'skipped: 0, decode failures: 0' in text
          and f'recompiled: {len(keep)}, stubs: 0' in text
          and os.path.exists(out + '/register_functions.cpp'))
    for fn in os.listdir(out):
        if fn.endswith('.cpp') and b'// ERROR' in open(f'{out}/{fn}', 'rb').read():
            ok = False
            print(f'// ERROR marker in {fn}')
    # End state: every audited function the config binds has a row and a generated entry.
    reg = open(out + '/register_functions.cpp', 'rb').read().decode('utf-8', 'replace') if ok else ''
    absent = [n for a, n in bound.items() if f'0x{a:x}' not in reg.lower() and f'0x{a:08x}' not in reg.lower()]
    summary = [l for l in text.splitlines() if l.startswith(('Functions processed', 'Unhandled', 'Warnings'))]
    print(f'audit set: {len(keep)} of {len(bound)} bound functions | ' + ' | '.join(summary)
          + ('' if ok and not missing and not absent else f'  FAILED (absent: {absent})'))
    return 0 if ok and not missing and not absent else 1


if __name__ == '__main__':
    sys.exit(main())
