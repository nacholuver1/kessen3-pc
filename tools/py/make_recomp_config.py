"""Build the ps2_recomp config from the ps2_analyzer output plus our hand-made overrides.

Usage: python -I tools/py/make_recomp_config.py <analyzer_toml> <ghidra_csv> <input_elf> <out_toml>
           [--prefix k3] [--jumptables FILE.toml ...] [--overrides FILE.json]

--prefix names the project: the host registers the generated functions through <prefix>RegisterResident.
--jumptables replaces the analyzer's [jump_tables] with the tables of tools/py/find_jumptables.py (the stock
analyzer finds only a handful of the game's switches). The Ghidra CSV should be the one fixed by
tools/py/fix_ghidra_csv.py (folded tail ranges trimmed); the script refuses a function range over 64 KB.

The analyzer TOML provides the SDK names (SCE symbol database), entry points and MMIO notes; the
Ghidra CSV provides the function boundaries. The overrides below are ours and are documented in
docs/research.md ("Analysis pipeline"). Every override checks that it applied, so a change in
the analyzer's output shows up here instead of slipping through silently.
"""
import csv as csvmod, os, re, struct, sys, tomllib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace(os.sep, '/')
GENERATED = ROOT + '/generated/'

# The overrides live in analysis/recomp_overrides.json (a player-side build step may read it too, so both make the
# same config). What they are:
# - skip: ranges never recompiled, address only ("@0xADDRESS"). NEVER "name@0xADDR": ps2_recomp then also skips EVERY
#   function with that name (two entries named caseD_3/caseD_5 once skipped 128 real switch-case blocks). Empty now.
# - extra_stubs: library functions the SCE symbol database does not match, bound by hand to runtime handlers
#   (a libcdvd function the symbol database leaves unmatched can spin forever on the IOP without CDVDFSV).
# - unbind: library functions the analyzer binds that must stay the game's own code. The toolkit's pow and fabs take
#   floats in $f12/$f14, but a Metrowerks game's are soft-float doubles in GPRs (a sibling game lost the numbers in
#   its message formatter). sprintf, rand, _mbtowc_r and __ieee754_rem_pio2f: a sibling game's --selftest HLE audit
#   found host and game copy disagree. The reason text of each entry says where it was observed.
# - patches: (address, original word, patched word). The original word is checked in the ELF: a site that does not hold
#   it stops the script (for example an emulator's COP2 MAC-flag patch, or a game-logic patch of ours).
OVERRIDES = os.path.join(ROOT, 'analysis', 'recomp_overrides.json')


def load_overrides(path):
    import json
    with open(path, encoding='utf-8') as f:
        d = json.load(f)
    assert d.get('format') == 1, f'{path}: unknown format'
    pairs = lambda key: [(e['entry'], e['why']) for e in d[key]]
    patches = [(int(e['address'], 16), int(e['original'], 16), int(e['value'], 16), e['why']) for e in d['patches']]
    return pairs('skip'), pairs('extra_stubs'), pairs('unbind'), patches


MAX_RANGE = 0x10000     # no function range may exceed this (a Ghidra tail fold gives a 60-byte function a huge range)


def elf_word(elf_bytes, address):
    """The 32-bit word at a virtual address of the ELF's PT_LOAD segments."""
    phoff = struct.unpack_from('<I', elf_bytes, 0x1C)[0]
    phentsize, phnum = struct.unpack_from('<HH', elf_bytes, 0x2A)
    for i in range(phnum):
        p_type, off, vaddr, _, filesz = struct.unpack_from('<5I', elf_bytes, phoff + i * phentsize)
        if p_type == 1 and vaddr <= address < vaddr + filesz:
            return struct.unpack_from('<I', elf_bytes, off + address - vaddr)[0]
    raise SystemExit(f'patch address {address:#x} is not in the ELF')


def fwd(p):
    p = p.replace('\\', '/')
    assert '"' not in p, f'path contains a double quote: {p}'
    return p


def sub_once(pattern, repl, text, what):
    new, n = re.subn(pattern, repl, text, count=1, flags=re.M | re.S)
    if n != 1:
        raise SystemExit(f'override "{what}" did not apply (pattern not found): check the analyzer output')
    return new


def take_opt(args, name, many=False):
    vals = []
    while name in args:
        k = args.index(name)
        vals.append(args[k + 1])
        del args[k:k + 2]
    return vals if many else (vals[-1] if vals else None)


def jump_table_section(jt_files):
    """The config's [jump_tables] section made from tools/py/find_jumptables.py's files (also written into a release
    as compiler/rows/jumptables.txt, so the player's build splices in the same text). Returns (text, table count)."""
    tables = {}
    for jf in jt_files:
        with open(jf, 'rb') as f:
            loaded = tomllib.load(f)
        for tb in loaded['jump_tables']['table']:
            a = int(tb['address'], 16)
            assert a not in tables, f'jump table {a:#x} declared twice (in {jf})'
            tables[a] = [(e['index'], int(e['target'], 16)) for e in tb['entries']]
    spans = sorted((a, a + 4 * len(v)) for a, v in tables.items())
    for (a0, a1), (b0, b1) in zip(spans, spans[1:]):
        assert a1 <= b0, f'jump tables overlap: {a0:#x} and {b0:#x}'
    parts = ['[jump_tables]\n# tools/py/find_jumptables.py\n']
    for a in sorted(tables):
        assert [i for i, _ in tables[a]] == list(range(len(tables[a]))), f'table {a:#x}: indices not 0..N-1'
        assert not any(t & 3 for _, t in tables[a]), f'table {a:#x}: unaligned target'
        parts.append(f'[[jump_tables.table]]\naddress = "0x{a:08X}"\nbase_register = 0\nentries = [\n')
        parts += [f'  {{ index = {i}, target = "0x{tg:08X}" }},\n' for i, tg in tables[a]]
        parts.append(']\n')
    return ''.join(parts), len(tables)


def main():
    args = sys.argv[1:]
    prefix = take_opt(args, '--prefix') or 'k3'
    jt_files = take_opt(args, '--jumptables', many=True)
    overrides = take_opt(args, '--overrides') or OVERRIDES
    assert re.fullmatch(r'[a-z][a-z0-9]*', prefix), f'bad prefix {prefix!r}'
    analyzer, csv, elf, out = args
    SKIP, EXTRA_STUBS, UNBIND, PATCHES = load_overrides(overrides)
    register_fn = f'{prefix}RegisterResident'
    t = open(analyzer).read()
    t = sub_once(r'^input = ".*?"$', f'input = "{fwd(elf)}"', t, 'input')
    t = sub_once(r'^ghidra_output = ".*?"$', f'ghidra_output = "{fwd(csv)}"', t, 'ghidra_output')
    assert '"' not in GENERATED
    t = sub_once(r'^output = ".*?"$', f'output = "{GENERATED}"', t, 'output')
    # Guest ABI: generated code includes ps2_guest_abi.h only and registers through <prefix>RegisterResident;
    # the host owns the function table.
    t = sub_once(r'^\[general\]\n', lambda m: m.group(0) + 'guest_abi = true\nguest_set_id = "resident"\n'
                 f'table_register_function = "{register_fn}"\n',
                 t, 'guest_abi')
    # The analyzer NOPs stores it thinks are self-modifying code; in the sibling games they are stores to
    # data, so every one of them would break the game. Dropped here; add real ones to the overrides' patches.
    elf_bytes = open(elf, 'rb').read()
    for address, original, _, why in PATCHES:
        found = elf_word(elf_bytes, address)
        assert found == original, f'patch site {address:#x} holds {found:08X}, not {original:08X} ({why})'
    ours = ''.join(f'  {{ address = "0x{a:08X}", value = "0x{v:08X}" }},  # {why}\n' for a, _, v, why in PATCHES)
    t = sub_once(r'^\[patches\].*?(?=^\[performance\])',
                 '[patches]\n# analyzer NOP patches removed: false positives (stores to data, not code)\n'
                 '# ours: tools/py/make_recomp_config.py PATCHES\n'
                 'instructions = [\n' + ours + ']\n\n', t, 'drop analyzer patches')
    with open(csv, newline='') as f:
        rows = list(csvmod.reader(f))
    assert rows[0] == ['Name', 'Start', 'End', 'Size'], f'unexpected CSV header: {rows[0]}'
    starts = {int(r[1], 16) for r in rows[1:] if r}
    huge = [(r[0], r[1], r[2]) for r in rows[1:] if r and int(r[2], 16) - int(r[1], 16) > MAX_RANGE
            and not r[0].startswith('entry_')]       # entry_ rows past the code are data blocks, never recompiled
    assert not huge, f'function ranges over {MAX_RANGE:#x} (tail fold? run tools/py/fix_ghidra_csv.py): {huge}'
    # Jump tables: ours replace the analyzer's. Tables must not overlap.
    njt = 0
    if jt_files:
        section, njt = jump_table_section(jt_files)
        t = sub_once(r'^\[jump_tables\].*?(?=^\[patches\])', lambda m: section + '\n', t, 'jump tables')

    def addr_of(entry):          # "name@0x00114C80" or "@0x114c80" -> 0x114C80; plain names -> None
        return int(entry.rsplit('@', 1)[1], 16) if '@' in entry else None
    for s, _ in SKIP:
        assert s.startswith('@0x'), f'skip entry {s} must be address-only ("@0x..."), never name@address'
        assert addr_of(s) in starts, f'skip entry {s} is not a function start in the Ghidra CSV (stale?)'
    for s, _ in EXTRA_STUBS:
        assert addr_of(s) in starts, f'hand binding {s} is not a function start in the Ghidra CSV'
    if SKIP:
        skip = 'skip = [\n' + ''.join(f'  "{s}",  # {why}\n' for s, why in SKIP) + ']'
        t = sub_once(r'^skip = \[\]$', skip, t, 'skip list')
    for s, _ in UNBIND:
        assert addr_of(s) in starts, f'unbind entry {s} is not a function start in the Ghidra CSV (it must be recompiled)'
        t = sub_once(r'^  "' + re.escape(s) + r'",\n', '', t, f'unbind {s}')
    extra = ''.join(f'  "{s}",  # hand binding: {why}\n' for s, why in EXTRA_STUBS)
    t = sub_once(r'^stubs = \[\n', lambda m: m.group(0) + extra, t, 'extra stubs')
    # End-state checks on the parsed config, not on the text.
    cfg = tomllib.loads(t)
    g = cfg['general']
    assert g['input'] == fwd(elf) and g['ghidra_output'] == fwd(csv), 'input paths not applied'
    assert g['output'] == GENERATED, 'output path not applied'
    assert g['guest_abi'] is True and g['table_register_function'] == register_fn and g['guest_set_id'] == 'resident', \
        'guest ABI not applied'
    wanted = [{'address': f'0x{a:08X}', 'value': f'0x{v:08X}'} for a, _, v, _ in PATCHES]
    assert cfg['patches'] == {'instructions': wanted}, f'patches section differs: {cfg["patches"]}'
    assert g['skip'] == [s for s, _ in SKIP], f'skip list differs: {g["skip"]}'
    for s, _ in EXTRA_STUBS:
        assert g['stubs'].count(s) == 1, f'hand binding {s} missing or duplicated'
        bound = g['stubs'] + g.get('untracked_stubs', []) + g.get('entry_points', [])
        others = [x for x in bound if x != s and addr_of(x) == addr_of(s)]
        assert not others, f'{addr_of(s):#x} is already named by the analyzer: {others}'
    for s, _ in UNBIND:
        bound = g['stubs'] + g.get('untracked_stubs', [])
        assert not [x for x in bound if addr_of(x) == addr_of(s)], f'{s} is still bound to a runtime handler'
    if jt_files:
        assert len(cfg['jump_tables']['table']) == njt, 'jump table count differs from the input'
    assert 0x100008 in starts, 'the ELF entry point 0x100008 has no row in the Ghidra CSV'
    named = len(g.get('stubs', [])) + len(g.get('untracked_stubs', []))
    assert named >= 200, f'only {named} stub names: did the SCE symbol database load?'
    open(out, 'w').write(t)
    print(f'wrote {out}: {named} stub names, {len(g.get("entry_points", []))} entry points, '
          f'{len(SKIP)} skips, {len(UNBIND)} unbound, {njt} jump tables, analyzer patches removed, '
          f'{len(PATCHES)} instruction patches')


if __name__ == '__main__':
    main()
