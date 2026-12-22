"""Scaffold check for the Kessen III port (run by CMake at configure, and by hand).

Fails (exit 1) when:
  1. app/ names another game's symbols (Kessen I: kessen1, k1_*, K1_*, "Kessen I "; Kessen II overlay/audit names);
  2. app/ holds a hex literal in the guest code range (0x100000-0x45FFFF) on a line not marked `K3-ADDR-OK`
     (game addresses belong in the config / generated tables, never hard-coded from another game);
  3. an override table is not empty (app/k3_override_tables.inc between its BEGIN/END markers, kOverrideCount in
     app/k3_overrides.cpp): stage 1 installs no game hooks.
`python -I tools/py/check_scaffold.py [--list]` prints every hit.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
APP = os.path.join(ROOT, 'app')
SKIP = {'k3_audit_addrs.inc'}          # generated name -> address table of THIS game
NAMES = re.compile(r'kessen1|\bk1_|\bK1_|\bk1[A-Z]|Kessen I\b|Kessen II\b|k2RegisterAudit|k2RegisterResident|k2_ovl|overlay_manager|Zhuge')
HEX = re.compile(r'\b0x0*([0-9A-Fa-f]{5,6})(?:u|U|ull|ULL|l|L)?\b|\b0x00([0-9A-Fa-f]{6})(?:u|U|ull|ULL)?\b')


def in_guest_range(text):
    v = int(text, 16)
    return 0x100000 <= v <= 0x45FFFF


def main():
    problems = []
    for fn in sorted(os.listdir(APP)):
        if fn in SKIP or not fn.endswith(('.cpp', '.h', '.inc', '.in')):
            continue
        for n, line in enumerate(open(os.path.join(APP, fn), encoding='utf-8', errors='replace'), 1):
            code = line
            if NAMES.search(code) and not line.lstrip().startswith(('//', '/*', '*')) and 'K3-NAME-OK' not in line:
                problems.append('%s:%d: other-game name: %s' % (fn, n, line.strip()[:100]))
            if 'K3-ADDR-OK' in line:
                continue
            for m in HEX.finditer(code):
                digits = m.group(1) or m.group(2)
                if in_guest_range(digits):
                    problems.append('%s:%d: guest-range hex literal 0x%s: %s' % (fn, n, digits, line.strip()[:100]))
                    break
    # override tables
    inc = open(os.path.join(APP, 'k3_override_tables.inc'), encoding='utf-8').read()
    a, b = inc.index('K3_OVERRIDE_TABLE_BEGIN'), inc.index('K3_OVERRIDE_TABLE_END')
    body = [l for l in inc[a:b].splitlines()[1:] if l.strip() and not l.strip().startswith('//')]
    if body:
        problems.append('k3_override_tables.inc: table not empty (%d lines)' % len(body))
    ov = open(os.path.join(APP, 'k3_overrides.cpp'), encoding='utf-8').read()
    # Overrides must be deliberate: kOverrideCount (with its static_assert) must equal the number of replaceFunction( calls.
    m = re.search(r'kOverrideCount\s*=\s*(\d+)\s*;', ov)
    calls = len(re.findall(r'\.replaceFunction\(', ov))
    if not m or ('static_assert(kOverrideCount == %s' % m.group(1)) not in ov:
        problems.append('k3_overrides.cpp: kOverrideCount or its static_assert is missing')
    elif int(m.group(1)) != calls:
        problems.append('k3_overrides.cpp: kOverrideCount %s != %d replaceFunction calls' % (m.group(1), calls))
    if problems:
        print('\n'.join(problems[:80]))
        if len(problems) > 80:
            print('... and %d more' % (len(problems) - 80))
        return 1
    print('ok: no other-game names, no guest-range literals, override tables empty, override count matches')
    return 0


sys.exit(main())
