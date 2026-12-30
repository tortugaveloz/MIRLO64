#!/usr/bin/env python3
"""The shipped controller database, pkg/pocket/Assets/n64/common/n64paddb.txt, through the runtime's own parser (../n64rt_padprof.h, built as padprof_host).
    python3 paddb_test.py [<n64paddb.txt> [<paddb_roms.txt>]]      (needs gcc)

docs/controllers.md, "The controller database", is the format. For the file as it ships:
  * at most PADPROF_DB_MAX bytes (64 KiB), ASCII, LF line ends;
  * every line that is not blank or a comment is a game's line: an ID of 4 characters, then rev= / crc= or not, then a profile, then '# ' and the title;
  * each such line is understood and is the one found for a ROM made for it (its ID, '?' as 'A'; its CRCs, or CRCs no crc= line has; its first rev=): no line is
    skipped as not understood, and none is shadowed by an earlier one (first match wins: a crc= line goes before its game's ID line);
  * no two lines for the same ID, rev= and crc=; no "database =", no "dock style =" or "sticks =" (a line cannot set them), no [all] and no per-player
    section ([p1] .. [p4]): every Dock pad, players 1-4, of a style gets the same;
  * each line gives something (no '-': the shipped file names games it helps); its parts are [pocket], [dock], [dock modern] and [dock no sticks] only,
    each at most once, [dock] before its variants, and no [dock n64] (the shipped [dock] is the N64-shaped pads' layout);
  * with "database = on" and a ROM no line is for, nothing is used (v1.0.2), and without "database = on" a ROM a line is for gets nothing either;
  * paddb_roms.txt (next to this file) has, for each line, the header of the ROM it was made for, read from that ROM (ID, revision, CRCs; no other ROM
    data): each entry's header finds its own line, so a wrong ID, rev= or crc= in a line fails here, and each line has its entry.
    Change both files together: a new line needs its ROM's entry;
  * docs/n64paddb.md (the per-game table, generated with the file) names every line's game."""
import os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
DB = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'pkg', 'pocket', 'Assets', 'n64', 'common', 'n64paddb.txt')
ROMS = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, 'paddb_roms.txt')
fails = []


def check(cond, what):
    if not cond: fails.append(what)
    return cond


def main():
    raw = open(DB, 'rb').read()
    dbmax = int(re.search(r'#define\s+PADPROF_DB_MAX\s+(0x[0-9A-Fa-f]+|\d+)', open(os.path.join(HERE, '..', 'n64rt_padprof.h')).read()).group(1), 0)
    check(len(raw) <= dbmax, 'the file has %d bytes, more than PADPROF_DB_MAX (%d)' % (len(raw), dbmax))
    check(all(b < 128 for b in raw), 'a byte that is not ASCII')
    check(b'\r' not in raw and raw.endswith(b'\n'), 'line ends other than LF, or no LF at the end')
    text = raw.decode('ascii', 'replace')
    tmp = tempfile.mkdtemp()
    host = os.path.join(tmp, 'padprof_host')
    subprocess.check_call(['gcc', '-O1', '-Wall', '-Wextra', '-Werror', '-o', host, os.path.join(HERE, 'padprof_host.c')])
    dbf = os.path.join(tmp, 'db.txt'); open(dbf, 'wb').write(raw)
    on = os.path.join(tmp, 'on.pad'); open(on, 'w').write('database = on\n')
    off = os.path.join(tmp, 'off.pad'); open(off, 'w').write('# no database\n')

    def lookup(hdr, pad=on):
        out = subprocess.run([host, '-d', '-B', dbf, '-H', hdr.hex(), pad], capture_output=True, text=True, check=True).stdout
        m = re.search(r'on (\d) database line (\d+) skipped (\d+)', out)
        return int(m.group(1)), int(m.group(2)), int(m.group(3))

    games, keys = [], {}
    LINE = re.compile(r'^(\S{4})((?:\s+(?:rev|crc)=\S+)*)\s+(\S.*?)\s+#\s+(\S.*)$')
    for no, l in enumerate(text.split('\n'), 1):
        s = l.strip()
        if not s or s[0] in '#;': continue
        m = LINE.match(l)
        if not check(m, 'line %d is not "<ID> [rev=..] [crc=..]  <profile>  # <title>": %r' % (no, l[:80])): continue
        ident, sel, prof, title = m.groups()
        rev = re.search(r'rev=([0-9,]+)', sel); crc = re.search(r'crc=([0-9A-Fa-f]{16})', sel)
        key = (ident.upper(), rev and rev.group(1), crc and crc.group(1).upper())
        check(key not in keys, 'line %d (%s) has the same ID, rev= and crc= as line %s' % (no, title, keys.get(key)))
        keys[key] = no
        check(prof != '-', 'line %d (%s): "-" (the shipped file has lines that give something)' % (no, title))
        check(not re.search(r'\[\s*p[1-4]\s*\]|\[\s*all\s*\]|database\s*=', prof, re.I), 'line %d (%s): a [p1]..[p4] or [all] section, or "database ="' % (no, title))
        check(not re.search(r'dock\s*style\s*=|sticks\s*=', prof, re.I), 'line %d (%s): "dock style =" or "sticks =" in a line' % (no, title))
        secs = [re.sub(r'\s+', ' ', x.strip().lower()) for x in re.findall(r'\[([^\]]*)\]', prof)]
        check(prof.lstrip().startswith('[') and secs and all(x in ('pocket', 'dock', 'dock modern', 'dock no sticks') for x in secs) and len(set(secs)) == len(secs)
              and all(secs.index('dock') < secs.index(x) for x in secs if x.startswith('dock ') and 'dock' in secs) and (not any(x.startswith('dock ') for x in secs) or 'dock' in secs),
              'line %d (%s): its parts are %s (want [pocket], [dock], then [dock modern] / [dock no sticks], each once)' % (no, title, secs))
        games.append((no, title, ident, rev and int(rev.group(1).split(',')[0]), crc and crc.group(1)))
    crcs = {g[4].upper() for g in games if g[4]}
    for no, title, ident, rev, crc in games:
        h = bytearray(0x40)
        h[0:4] = b'\x80\x37\x12\x40'
        h[0x3B:0x3F] = ident.replace('?', 'A').encode('ascii')
        h[0x3F] = rev or 0
        c = crc or next(x for x in ('0123456789ABCDEF', 'FEDCBA9876543210', '1111111111111111') if x not in crcs)
        h[0x10:0x18] = bytes.fromhex(c)
        used, found, skipped = lookup(bytes(h))
        check(found == no and skipped == 0 and used, 'line %d (%s): a ROM made for it finds line %d (%d lines for it not understood)' % (no, title, found, skipped))
        if no == games[0][0]:
            check(lookup(bytes(h), off)[:2] == (0, 0), 'without "database = on" the database is used')
    # the real headers: each line is the one found for the ROM it was made for
    titles = {}
    for no, title, *_ in games: titles.setdefault(title, []).append(no)
    seen = set()
    for l in open(ROMS):
        s = l.strip()
        if not s or s.startswith('#'): continue
        m = re.match(r'^(0x[0-9A-Fa-f]{8}|\w{4})\s+(\d+)\s+([0-9A-Fa-f]{16})\s+#\s+(\S.*)$', s)
        if not check(m, '%s: not "<ID> <rev> <CRC1><CRC2>  # <title>": %r' % (os.path.basename(ROMS), s[:80])): continue
        ident, rev, crc, title = m.groups()
        nos = titles.get(title, [])
        if not check(len(nos) == 1, '%s: %s has %d lines in the database, not 1' % (os.path.basename(ROMS), title, len(nos))): continue
        seen.add(title)
        h = bytearray(0x40)
        h[0:4] = b'\x80\x37\x12\x40'
        h[0x3B:0x3F] = bytes.fromhex(ident[2:]) if ident.startswith('0x') else ident.encode('ascii')
        h[0x3F] = int(rev)
        h[0x10:0x18] = bytes.fromhex(crc)
        used, found, skipped = lookup(bytes(h))
        check(found == nos[0] and skipped == 0 and used, 'line %d (%s): its ROM (%s rev %s, CRCs %s) finds line %d' % (nos[0], title, ident, rev, crc, found))
    for no, title, *_ in games: check(title in seen, 'line %d (%s): no entry in %s' % (no, title, os.path.basename(ROMS)))
    table = open(os.path.join(ROOT, 'docs', 'n64paddb.md')).read() if len(sys.argv) <= 1 else None
    if table is not None:
        for no, title, *_ in games: check('| %s |' % title in table, 'line %d (%s): no row in docs/n64paddb.md' % (no, title))
    h = bytearray(0x40); h[0:4] = b'\x80\x37\x12\x40'; h[0x3B:0x3F] = b'Z#9Z'
    check(lookup(bytes(h))[:2] == (0, 0), 'a ROM no line is for gets a line, or a profile')
    for f in fails: print('FAIL', f)
    print('paddb_test: %s: %d bytes, %d lines for games, every one understood and found for its ROM (synthesized and the real header in %s): %s' % (
        os.path.relpath(DB, ROOT) if os.path.abspath(DB).startswith(ROOT + os.sep) else DB, len(raw), len(games), os.path.basename(ROMS), 'FAIL' if fails else 'PASS'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
