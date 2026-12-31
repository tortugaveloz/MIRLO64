#!/usr/bin/env python3
"""The controller profiles (../n64rt_padprof.h, through padprof_host.c) against a spec written here from docs/controllers.md ("Controller profiles") alone:
its own parse of the files (regular expressions and dictionaries, not the C's tables) and pad_test.py's spec of the v1.0.2 mapping for what follows.
    python3 padprof_test.py        (needs gcc)

  1. cases worked out by hand: a profile and what the N64 controller must read (off-centre sticks, type 2 pads with stick bytes, players), and one or more
     cases for each finding of the reviews (the game's file over default.pad in any section, the GameShark picker's Start, files too big, signs and
     control characters, CR line ends, pads of other kinds)
  2. the page's example, as written there: what its comments say, and the handheld's reach with the keys the Pocket has
  3. no file, an empty file, a file of comments or of lines not understood: exactly the v1.0.2 mapping (pad_test.spec), all pad types and settings
  4. random profiles (good and bad lines, sections, case, CR LF and CR, a byte order mark, control characters), one or two files, x random key words,
     sticks, pad types, players and settings: C == spec
  5. the controller database: lines found and passed over by hand (a selector that is not well formed, a profile not wholly understood, a file too big),
     "database =" in either file, the precedence (your files and the menu over the line), the page's examples (and the handheld's reach with them), and
     random databases with random files and menus: C == spec"""
import importlib.util, itertools, os, random, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location('pad_test', os.path.join(HERE, 'pad_test.py'))
pad_test = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(pad_test)
spec, K, N = pad_test.spec, pad_test.K, pad_test.N
DOC = open(os.path.join(HERE, '..', '..', '..', 'docs', 'controllers.md')).read()

# ---- the spec: docs/controllers.md, "Controller profiles" --------------------------------------------------------------------------------------
FILE_MAX = 16 * 1024                                   # "A file over 16 KiB is not used at all"
BUTTONS = {'a': 'A', 'b': 'B', 'z': 'Z', 'l': 'L', 'r': 'R', 'start': 'START', 'cup': 'CUP', 'cdown': 'CDOWN', 'cleft': 'CLEFT', 'cright': 'CRIGHT'}
# the table at the top of the page: each N64 button's Pocket key (pad_test's key names)
DEFAULT_KEY = {'A': 'A', 'B': 'B', 'Z': 'L1', 'L': 'L2', 'R': 'R1', 'START': 'start', 'CUP': 'R2', 'CDOWN': 'select', 'CLEFT': 'Y', 'CRIGHT': 'X'}
KEYNAME = {'a': 'A', 'b': 'B', 'x': 'X', 'y': 'Y', 'l': 'L1', 'r': 'R1', 'zl': 'L2', 'zr': 'R2', 'select': 'select', 'start': 'start',
           'l1': 'L1', 'r1': 'R1', 'l2': 'L2', 'r2': 'R2'}
HANDHELD_KEYS = ['A', 'B', 'X', 'Y', 'L1', 'R1', 'select', 'start']      # "The handheld has no ZL or ZR"
# an option -> (word, shift, width, {value: the menu option's value}): the menu's options of the same name (interact.json), in the fields
# docs/mips.md gives them ("Controllers and settings")
SETTINGS = {
    'stick':      (1, 15, 5, {'dpad': 0, 'lstick': 1, 'rstick': 2, 'none': 3}),
    'dpad':       (1, 22, 2, {'none': 0, 'dpad': 1, 'lstick': 2, 'rstick': 3}),
    'cbuttons':   (1, 10, 5, {'none': 0, 'rstick': 1, 'lstick': 2, 'dpad': 3}),
    'rmodifier':  (0, 10, 5, {'none': 0, 'facecbuttons': 1, 'face': 1, 'joystickhalfpress': 2, 'half': 2}),
    'startmacro': (1, 0, 5, None),
    'deadzone':   (1, 5, 5, None),
}
OTHER_NAMES = {'rasmodifier': 'rmodifier', 'stickdeadzone': 'deadzone'}     # "(or R as modifier)", "(or stick dead zone)"
CHORDS = {frozenset(('cleft', 'cright')): 13, frozenset(('cdown', 'cup')): 14, frozenset(('cdown', 'cleft')): 15, frozenset(('cdown', 'cright')): 16,
          frozenset(('cup', 'cleft')): 17, frozenset(('cup', 'cright')): 18, frozenset(('select', 'start')): 12}
SECTIONS = ('all', 'pocket', 'dock', 'p1', 'p2', 'p3', 'p4', 'dockn64', 'dockmodern', 'docknosticks')
STYLES = ('n64', 'modern')                             # "dock style = n64 or dock style = modern"
STICKS = ('on', 'off')                                 # "sticks = off (or sticks = on, the default), in the same sections as dock style"
SWAP = ('off', 'on')                                   # "swap sticks = on (or swap sticks = off, the default), in the same sections as dock style"
STYLE_IN = ('all', 'dock', 'p1', 'p2', 'p3', 'p4')     # "in [all], [dock] or a player's section"; "In [pocket] or a [dock ...] section ... not understood"
C_ORDER = ('CUP', 'CDOWN', 'CLEFT', 'CRIGHT')          # "C-Up, C-Down, C-Left, C-Right in turn""
MENU_DEFAULT = (0, 3 << 5)                             # the menu's defaults (in bold on the page): every option at 0 but the dead zone, 10 % (3)


def norm(s):
    """'In names and in values that are words, case, spaces, - and _ do not matter'"""
    return re.sub(r'[ \t\-_]', '', s).translate(str.maketrans('ABCDEFGHIJKLMNOPQRSTUVWXYZ', 'abcdefghijklmnopqrstuvwxyz'))


def value_of(setting, val):
    """an option's value as written -> the menu option's value, or None"""
    if setting == 'deadzone':                          # "0 to 70 in steps of 5: one to three digits (no sign), with a % after them or not"
        m = re.fullmatch(r'[ \t]*([0-9]{1,3})[ \t]*%?[ \t]*', val)
        return int(m.group(1)) // 5 + 1 if m and int(m.group(1)) <= 70 and int(m.group(1)) % 5 == 0 else None
    v = norm(val)
    if setting == 'startmacro':                        # "(the two in either order)"
        if v == 'none': return 0
        parts = v.split('+')
        return CHORDS.get(frozenset(parts)) if len(parts) == 2 else None
    return SETTINGS[setting][3].get(v)


def statement(val_key, val):
    """a `name = value` -> ('btn', button, keys), ('set', option, value) or ('style', None, n64 | modern), or None if it is not understood"""
    key = OTHER_NAMES.get(norm(val_key), norm(val_key))
    if key == 'dockstyle':
        return ('style', None, norm(val)) if norm(val) in STYLES else None
    if key == 'sticks':
        return ('sticks', None, norm(val)) if norm(val) in STICKS else None
    if key == 'swapsticks':
        return ('swap', None, norm(val)) if norm(val) in SWAP else None
    if key in BUTTONS:                                 # "several separated by ',', or none alone"
        items = [norm(x) for x in val.split(',')]
        if any(x not in KEYNAME and x != 'none' for x in items) or ('none' in items and len(items) > 1): return None
        return ('btn', BUTTONS[key], frozenset(KEYNAME[x] for x in items if x != 'none'))
    if key in SETTINGS:
        x = value_of(key, val)
        return None if x is None else ('set', key, x)
    return None


def parse(text):
    """a file -> {section: {'btn': {button: keys}, 'set': {option: value}, 'style': n64 | modern | None}, '_db': its "database =" (None, 'on', 'off'),
    '_bad': the lines not understood, '_style': a "dock style" line understood}"""
    out = {s: {'btn': {}, 'set': {}, 'style': None, 'sticks': None, 'swap': None} for s in SECTIONS}
    out['_db'], out['_bad'], out['_style'] = None, 0, False
    sec = 'all'
    for i, line in enumerate(re.split(r'[\r\n]', text)):          # "Lines end with LF, CR LF or CR"
        if i == 0: line = line.removeprefix('\ufeff')               # "a UTF-8 byte order mark at the start of the file is ignored"
        line = re.split(r'[#;]', line, maxsplit=1)[0].strip(' \t')   # "# or ; starts a comment"
        if not line: continue
        if re.search(r'[\x00-\x08\x0a-\x1f\x7f]', line):            # "a control character such as a NUL": the line, or the section line and its lines
            if line.startswith('['): sec = None
            out['_bad'] += 1
            continue
        if line.startswith('['):                                    # "A line may follow its section on the same line"
            m = re.match(r'\[([^\]]*)\](.*)$', line)
            sec = norm(m.group(1)) if m and norm(m.group(1)) in SECTIONS else None
            if sec is None: out['_bad'] += 1
            line = m.group(2).strip(' \t') if m else ''
            if not line: continue
        if sec is None or '=' not in line:
            out['_bad'] += 1
            continue
        key, val = line.split('=', 1)
        if norm(key) == 'database':                                 # "database = on (a line in any section: it is the file's)"
            if norm(val) in ('on', 'off'): out['_db'] = norm(val)
            else: out['_bad'] += 1
            continue
        st = statement(key, val)
        if st and st[0] in ('style', 'sticks', 'swap'):
            if sec in STYLE_IN: out[sec][st[0]] = st[2]; out['_style'] = True
            else: out['_bad'] += 1
        elif st: out[sec][st[0]][st[1]] = st[2]                    # "A later line for the same name in the same section replaces the earlier one"
        else: out['_bad'] += 1
    return out


def use_db(profs):
    """"the game's file's line beats default.pad's, and with neither the database is off" (profs: default.pad's, the game's; None for none)"""
    flags = [p['_db'] for p in profs if p and p['_db']]
    return bool(flags) and flags[-1] == 'on'


DB_MAX = 64 * 1024                                     # "the file has at most 64 KiB (a bigger one is not used)"


def db_line(text, hdr):
    """the database: the profile of the first line that matches the 64-byte header `hdr` and is understood ({} for '-' or nothing), None for no line"""
    if len(text.encode()) > DB_MAX: return None
    for i, line in enumerate(re.split(r'\r\n|\r|\n', text)):
        if i == 0: line = line.removeprefix('\ufeff')
        line = re.split(r'[#;]', line, maxsplit=1)[0]               # "# or ; starts a comment, to the end of the line"
        bad = bool(re.search(r'[\x00-\x08\x0a-\x1f\x7f]', line))     # "a control character"
        words = re.split(r'[ \t]+', line.strip(' \t'))
        if len(words[0]) != 4: continue
        hit = all(a == '?' or a.lower() == chr(b).lower() for a, b in zip(words[0], hdr[0x3B:0x3F]))
        rest = line.strip(' \t')[4:].lstrip(' \t')
        while rest:
            w = re.split(r'[ \t]', rest, maxsplit=1)[0]
            if w[:3].lower() == 'rev':                              # "a word after the ID that starts with rev or crc and is not written exactly as above"
                if not re.fullmatch(r'[Rr][Ee][Vv]=[0-9]{1,3}(,[0-9]{1,3})*', w): bad = True
                elif hdr[0x3F] not in [int(x) for x in w[4:].split(',')]: hit = False
            elif w[:3].lower() == 'crc':
                if not re.fullmatch(r'[Cc][Rr][Cc]=[0-9A-Fa-f]{16}', w): bad = True
                elif bytes.fromhex(w[4:]) != bytes(hdr[0x10:0x18]): hit = False
            else:
                break
            rest = rest[len(w):].lstrip(' \t')
        rest = rest.rstrip(' \t')
        if not hit: continue
        if bad: continue
        if rest == '-': return {}                                    # "(- for the profile) none"
        prof = parse(rest.replace('|', '\n'))                      # "the profile on one line with | where a file would have a new line"
        if prof['_bad'] or prof['_db'] or prof['_style']: continue  # "a profile with a line that would not be understood in a file (or a database = or a dock style =)"
        if not any(prof[s]['btn'] or prof[s]['set'] for s in SECTIONS): continue     # "a line with an ID and no profile ... is skipped too"
        return prof
    return None


def style(profs, player, what='style'):
    """a player's Dock style (or 'sticks'): in a file the player's section over [dock] over [all]; the game's file over default.pad; none (on) with neither"""
    out = {'style': None, 'sticks': 'on', 'swap': 'off'}[what]
    for prof in profs:
        mine = [prof[s][what] for s in ('all', 'dock', 'p%d' % (player + 1)) if prof[s][what]]
        if mine: out = mine[-1]
    return out


def for_pad(prof, player, typ, variant=None):
    """one file worked out for a controller: [all], then [pocket], or [dock] and its variant ([dock n64], [dock modern], [dock no sticks], or none), then
    the player's -> (buttons, options, whether any of these sections has a line)"""
    kinds = ('pocket',) if typ == 1 else ('dock',) + (('dock' + variant,) if variant else ()) if typ in (2, 3) else ()
    btn, st, on = {}, {}, False
    for s in ('all',) + kinds + ('p%d' % (player + 1),):
        btn.update(prof[s]['btn']); st.update(prof[s]['set'])
        on = on or bool(prof[s]['btn'] or prof[s]['set'])
    return btn, st, on


def stickless(profs, player, typ, joy):
    """("A Dock controller has no sticks when its player's sticks are off, or it is a controller the Dock reports without analog sticks (KEY_TYPE 2),
    whatever its stick bytes")"""
    return typ in (2, 3) and (style(profs, player, 'sticks') == 'off' or typ == 2)


def give_c_keys(src):
    """("each C button (C-Up, C-Down, C-Left, C-Right in turn) that no key presses gets one: its key in the table at the top of this page (ZR, Select, Y, X) if
    that key is free -- no other button has it, or each that has it has another key too (it then loses this one) --, else the first of ZR, Select, Y, X
    that is free, else its own key in the table, shared with the buttons on it")"""
    for c in C_ORDER:
        if src[c]: continue
        got = None
        for key in [DEFAULT_KEY[c]] + [DEFAULT_KEY[x] for x in C_ORDER]:
            if all(not (key in ks and ks <= {key}) for o, ks in src.items() if o != c):
                got = key; break
        if got:
            for o in src: src[o] = src[o] - {got}
        else: got = DEFAULT_KEY[c]
        src[c] = {got}


def expected(profs, player, keys, joy, s0, s1, db=None):
    """what the N64 controller reads: the files in turn (default.pad, then the game's: what a later one sets replaces), the database's line `db` under them,
    then the v1.0.2 mapping (pad_test.spec) with the keys the profile's buttons have and its options"""
    typ = keys >> 28
    if typ not in (1, 2, 3):                           # "[pocket] the Pocket's own buttons, [dock] the controllers in the Dock": nothing else
        return spec(keys, joy, s0, s1)
    btn, st, on = {}, {}, False
    less = stickless(profs, player, typ, joy)
    var = 'nosticks' if less else style(profs, player)  # (the files' styles: "The database cannot set it"; "[dock no sticks] instead of [dock n64] or [dock modern]")
    for p in profs:
        b, o, used = for_pad(p, player, typ, var)
        btn.update(b); st.update(o); on = on or used
    on = on or (typ in (2, 3) and style(profs, player, 'sticks') == 'off')     # ("sticks = off alone is a profile for that player's Dock controller")
    swap = typ in (2, 3) and not less and style(profs, player, 'swap') == 'on'
    on = on or swap                                    # ("swap sticks = on alone is a profile for that player's Dock controller")
    if db:                                             # "A button it sets counts only if neither .pad file sets that button for that controller"
        b, o, used = for_pad(db, player, typ, var)
        on = on or used
        for k, v in b.items(): btn.setdefault(k, v)
        for name, x in o.items():                      # "An option it sets counts only if neither .pad file sets it ..., and only while that option is at its
            if name in st: continue                    #  default in the core's menu"
            w, sh, width, _ = SETTINGS[name]
            m = ((1 << width) - 1) << sh
            if ((s0, s1)[w] & m) in (MENU_DEFAULT[w] & m, 0): st[name] = x     # ("or not yet set by the Pocket: the option's 0")
    if not on: return spec(keys, joy, s0, s1)
    for name, x in st.items():
        w, sh, width, _ = SETTINGS[name]
        m = ((1 << width) - 1) << sh
        if w == 0: s0 = (s0 & ~m) | x << sh
        else: s1 = (s1 & ~m) | x << sh
    src = {b: set(btn.get(b, {DEFAULT_KEY[b]})) for b in DEFAULT_KEY}
    if swap:                                           # "an option set to the L stick reads the R stick, and the reverse: Stick, C buttons and D-pad"
        for name in ('stick', 'cbuttons', 'dpad'):
            w, sh, width, vals = SETTINGS[name]
            m = ((1 << width) - 1) << sh
            other = {vals['lstick']: vals['rstick'], vals['rstick']: vals['lstick']}
            if (s1 & m) >> sh in other: s1 = (s1 & ~m) | other[(s1 & m) >> sh] << sh
    if less:                                           # "no option that reads a stick, wherever the option comes from (a file, the database or the menu): Stick is
        c_stick = False                                # D-pad, and C buttons or D-pad set to a stick are None"
        for name, sticks in (('stick', ('lstick', 'rstick')), ('cbuttons', ('lstick', 'rstick')), ('dpad', ('lstick', 'rstick'))):
            w, sh, width, vals = SETTINGS[name]
            m = ((1 << width) - 1) << sh
            if (s1 & m) >> sh in [vals[v] for v in sticks]:
                s1 = (s1 & ~m) | (vals['dpad'] if name == 'stick' else vals['none']) << sh
                c_stick = c_stick or name == 'cbuttons'
        if c_stick: give_c_keys(src)                   # "If C buttons was a stick, ..."
    held = {n for n, bit in K.items() if keys >> bit & 1}
    table = set(DEFAULT_KEY.values())
    pressed = {b for b, ks in src.items() if ks & held}  # "each button is pressed by the keys the profile names ... a key no button has presses nothing"
    sees = {h for h in held if h not in table} | {DEFAULT_KEY[b] for b in pressed}      # "the options then work on the buttons as the profile left them"
    k2 = (keys & ~0xFFFF) | sum(1 << K[h] for h in sees) | (keys & (1 << 12 | 1 << 13))
    return spec(k2, joy, s0, s1)


def file_prof(text):
    """a file as the runtime takes it: not used if it is over 16 KiB"""
    return None if len(text.encode()) > FILE_MAX else parse(text)


# ---- the C ---------------------------------------------------------------------------------------------------------------------------------------
class C:
    def __init__(self, tmp):
        self.tmp, self.exe, self.n = tmp, os.path.join(tmp, 'padprof_host'), 0
        subprocess.check_call(['gcc', '-O1', '-Wall', '-Wextra', '-Werror', '-o', self.exe, os.path.join(HERE, 'padprof_host.c')])

    def file(self, text, name=None):
        self.n += 1
        p = os.path.join(self.tmp, name or 'f%d.pad' % self.n)
        open(p, 'w', newline='').write(text)
        return p

    def run(self, cases, default=None, game=None, opts=()):
        args = [self.exe] + list(opts) + (['-G', game] if game else []) + ([default] if default else [])
        out = subprocess.run(args, input=''.join('%x %x %x %x %x\n' % c for c in cases), capture_output=True, text=True, check=True).stdout.split('\n')
        if '-P' in opts: return [int(l, 16) for l in out[:len(cases)]]
        return [tuple(int(x, 16) if i == 0 else int(x) for i, x in enumerate(l.split())) for l in out[:len(cases)]]


b = lambda *ks: sum(1 << K[x] for x in ks)
T1, T2, T3 = 1 << 28, 2 << 28, 3 << 28
CENTRE = 0x80808080
joy = lambda lx, ly, rx, ry: (lx & 255) | (ly & 255) << 8 | (rx & 255) << 16 | (ry & 255) << 24
S_LSTICK = 1 << 15                                     # the menu: Stick = L stick
GP_START = 1 << 9                                      # (n64rt_gspad.h: the picker's "play")


class Test:
    def __init__(self):
        self.tmp = tempfile.mkdtemp()
        self.c = C(self.tmp)
        self.rng = random.Random(1064)
        self.fails = 0
        self.counts = {}

    def fail(self, msg):
        self.fails += 1
        if self.fails <= 20: print(msg)

    def count(self, what, n):
        self.counts[what] = self.counts.get(what, 0) + n

    def hand(self, label, texts, cases):
        """cases (player, keys, joy, set0, set1, button, x, y) worked out by hand: C and the spec both give them. texts: (default.pad, game file), None for none"""
        d, g = (self.c.file(t) if t is not None else None for t in texts)
        profs = [p for p in (file_prof(t) if t is not None else None for t in texts) if p]
        got = self.c.run([c[:5] for c in cases], d, g)
        for c, gt in zip(cases, got):
            w = expected(profs, *c[:5])
            if gt != tuple(c[5:]) or w != tuple(c[5:]):
                self.fail('HAND %s %s: C %s, spec %s, by hand %s' % (label, tuple('%x' % x for x in c[:5]), gt, w, c[5:]))
        self.count('by hand', len(cases))

    def against_spec(self, label, texts, cases):
        d, g = (self.c.file(t) if t is not None else None for t in texts)
        profs = [p for p in (file_prof(t) if t is not None else None for t in texts) if p]
        got = self.c.run(cases, d, g)
        for c, gt in zip(cases, got):
            w = expected(profs, *c)
            if gt != w: self.fail('MISMATCH %s: player %d keys %08x joy %08x set0 %08x set1 %08x: C %s, spec %s' % (label, *c, gt, w))
        return len(cases)

    # 1. by hand ------------------------------------------------------------------------------------------------------------------------------
    def by_hand(self):
        hand = ('# Banjo-Tooie: handheld C-Up on Select, C-Down on ZR; the Dock: Z on ZL, L on L, its D-pad on, no Start macro\n'
                '[pocket]\nC-Up = Select\nC-Down = ZR\nr modifier = face C buttons\n'
                '[dock]\r\nZ = ZL\r\nL = L\r\nd-pad = D-pad\r\nstart macro = none\r\nr modifier = none\r\n'
                '[p2]\nstick = R stick\n')
        self.hand('profile', (hand, None), [
            (0, T1 | b('select'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),               # Pocket: Select is C-Up
            (0, T1 | b('R2'), CENTRE, 0, S_LSTICK, N['CDOWN'], 0, 0),                 # ZR is C-Down
            (0, T1 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # Z stays on L
            (0, T1 | b('R1', 'X'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),              # R + X: C-Up (R as modifier, face C buttons)
            (0, T1 | b('up'), joy(0x80, 0x00, 0x80, 0x80), 0, S_LSTICK, 0, 0, 80),    # the Pocket's D-pad is the stick (no stick on type 1), no N64 D-pad
            (0, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # Dock: ZL is Z
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # L is L
            (0, T3 | b('select'), CENTRE, 0, S_LSTICK, N['CDOWN'], 0, 0),             # Select is C-Down (the [pocket] swap is not the Dock's)
            (0, T3 | b('R1', 'X'), CENTRE, 1 << 10, S_LSTICK | 14, N['R'] | N['CRIGHT'], 0, 0),   # R is R, X C-Right: no modifier, whatever the menu says
            (0, T3 | b('start'), CENTRE, 0, S_LSTICK | 14, N['START'], 0, 0),         # Start is Start, the menu's macro or not
            (0, T3 | b('up'), CENTRE, 0, S_LSTICK, N['DUP'], 0, 0),                   # the Dock pad's D-pad is the N64's (stick centred)
            (0, T3, joy(0xFF, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, 80, 0),              # its left stick, full right
            (0, T3, joy(0xC0, 0x40, 0x80, 0x80), 0, S_LSTICK, 0, 37, 37),             # 64 right, 64 up: r = 90, zone 16: 64 * 74 * 80 / (90 * 111) = 37
            (0, T2, joy(0x80, 0xFF, 0x80, 0x80), 0, S_LSTICK, 0, 0, 0),               # a type 2 pad has no sticks for a profile, whatever its bytes: not read
            (0, T2 | b('down'), joy(0x80, 0xFF, 0x80, 0x80), 0, S_LSTICK, N['DDOWN'], 0, -80),  # its D-pad is the joystick (and the N64's D-pad)
            (0, T2 | b('left'), joy(0, 0, 0, 0), 0, S_LSTICK, N['DLEFT'], -80, 0),    # a type 2 pad sending 0: the D-pad is the stick and the N64's D-pad
            (1, T3, joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, 0, -80, 0),             # player 2: R stick
            (1, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, 0, 0),               # player 2's left stick moves nothing
            (2, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),             # player 3: the left stick
        ])
        # review 2, M6: what the game's file sets beats default.pad in any section (not only the same one)
        self.hand('M6 game [all] over default [dock]', ('[dock]\nZ = ZL\n', '[all]\nZ = L\n'), [
            (1, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # the Dock pad's L is Z (the game's [all])
            (1, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # ZL is L again: default.pad's Z = ZL is replaced, L keeps its key
            (0, T1 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),
        ])
        self.hand('M6 game [all] over default [p1]', ('[p1]\nZ = none\n', '[all]\nZ = L\n'), [
            (0, T1 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # player 1's Z is the game's, not default.pad's none
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),
        ])
        self.hand('M6 options too', ('[p2]\nstart macro = none\nstick = R stick\n', 'start macro = C-Down + C-Up\n'), [
            (1, T3 | b('select', 'R2'), CENTRE, 0, S_LSTICK, N['START'], 0, 0),      # the game's macro (in [all]) over default.pad's [p2] none
            (1, T3, joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, 0, -80, 0),             # default.pad's [p2] stick stays: the game does not set it
        ])
        self.hand('within a file the player wins', ('[p1]\nZ = R\n[all]\nZ = ZL\n[dock]\nZ = A\n', None), [
            (0, T3 | b('R1'), CENTRE, 0, S_LSTICK, N['Z'] | N['R'], 0, 0),            # [p1] over [dock] over [all], whatever their order in the file
            (1, T3 | b('A'), CENTRE, 0, S_LSTICK, N['Z'] | N['A'], 0, 0),             # player 2's Dock pad: [dock]
            (1, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),            # player 2 on the Pocket's keys: [all]
        ])
        # review 2, LOW: numbers with a sign or two numbers, control characters, CR line ends, a mark that is not at the start, other kinds of pad
        self.hand('control characters', (None, 'Z = ZL\x00junk\n[dock\x01]\nA = B\n[pocket]\nB = A\n'), [
            (0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # "Z = ZL<NUL>junk": not understood, ZL stays L
            (0, T3 | b('A'), CENTRE, 0, S_LSTICK, N['A'], 0, 0),                      # the section line with a control character and its line: skipped
            (0, T1 | b('A'), CENTRE, 0, S_LSTICK, N['B'] | N['A'], 0, 0),             # [pocket] B = A: A is B (and A)
        ])
        self.hand('CR line ends', ('[dock]\rZ = ZL\rL = L\r[pocket]\rZ = R\r', None), [
            (0, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # an old Mac's file is lines too
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),
            (0, T1 | b('R1'), CENTRE, 0, S_LSTICK, N['Z'] | N['R'], 0, 0),
        ])
        self.hand('a mark not at the start', ('Z = R\n\ufeffA = B\n', None), [
            (0, T1 | b('B'), CENTRE, 0, S_LSTICK, N['B'], 0, 0),                      # the second line's name is not "A": not understood
            (0, T1 | b('R1'), CENTRE, 0, S_LSTICK, N['Z'] | N['R'], 0, 0),
        ])
        self.hand('R as modifier after a swap', ('A = B\nB = A\n', None), [         # "Face C buttons turns the keys of C-Right, B, C-Left and A (wherever
            (0, T1 | b('R1', 'B'), CENTRE, 1 << 10, S_LSTICK, N['CRIGHT'], 0, 0),     #  the profile put them) into C-Up, C-Down, C-Left and C-Right"
            (0, T1 | b('R1', 'A'), CENTRE, 1 << 10, S_LSTICK, N['CDOWN'], 0, 0),
            (0, T1 | b('R1', 'X'), CENTRE, 1 << 10, S_LSTICK, N['CUP'], 0, 0),
        ])
        self.hand('other kinds of pad', ('Z = ZL\n', None), [
            (0, b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                          # KEY_TYPE 0, 4, 5: no profile (v1.0.2: ZL is L)
            (0, 4 << 28 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),
            (0, 5 << 28 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),
            (0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),            # the Pocket's: ZL is Z, and L (not named: its key stays ZL)
        ])
        # the Dock styles: [dock n64] / [dock modern] after [dock], by each player's "dock style"; [dock] alone when no file says; the game's file's over default.pad's
        sty = '[dock]\nZ = ZL\n[dock n64]\nL = L\nd-pad = D-pad\n[dock modern]\nZ = ZL, ZR\nC-Up = none\n[pocket]\nZ = R\n'
        self.hand('styles: none given ([dock] alone)', (sty, None), [
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # ZR still C-Up: neither [dock n64] nor [dock modern]
            (3, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),            # ZL is Z ([dock]) and still L: L = L is [dock n64]'s, not this pad's
            (3, T3 | b('L1'), CENTRE, 0, S_LSTICK, 0, 0, 0),                          # L1: nothing (Z moved off it, and L is not on it)
            (1, T2 | b('up'), CENTRE, 0, S_LSTICK, 0, 0, 80),                         # a type 2 pad is a Dock pad too: no N64 D-pad ([dock n64]'s)
            (0, T1 | b('R1'), CENTRE, 0, S_LSTICK, N['Z'] | N['R'], 0, 0),            # the Pocket's keys: [pocket], no style
        ])
        self.hand('styles: per player', ('[p1]\ndock style = n64\n[p3]\ndock style = N 64\n[p4]\ndock style = Modern\n' + sty, None), [
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # player 1, n64: L on L ([dock n64])
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # ZR still C-Up ([dock modern] is not player 1's)
            (0, T3 | b('up'), CENTRE, 0, S_LSTICK, N['DUP'], 0, 0),                   # its D-pad the N64's
            (1, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # player 2: none, [dock] alone
            (2, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # player 3: "N 64" is n64 (spaces do not matter)
            (3, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # player 4: modern
            (0, T1 | b('R1'), CENTRE, 0, S_LSTICK, N['Z'] | N['R'], 0, 0),            # player 1 on the Pocket's keys: [pocket], no style
        ])
        self.hand('styles: [all] < [dock] < [pN], wherever they are', ('[p2]\ndock style = modern\n[dock]\ndock style = n64\n[all]\ndock style = modern\n' + sty, None), [
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),                     # [dock] n64 over [all] modern
            (1, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # [p2] modern over [dock]
        ])
        self.hand('styles: the game\'s over default.pad\'s, in any section', ('[p1]\ndock style = n64\n' + sty, '[all]\ndock style = modern\n'), [
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # the game's [all] modern beats default.pad's [p1] n64
        ])
        self.hand('styles: the game\'s [dock n64] over default.pad\'s [dock]', ('dock style = n64\n[dock]\nZ = ZL\nL = L\n', '[dock n64]\nZ = L\n'), [
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),            # the game's Z = L (default.pad's L = L stays: the game does not set L)
            (0, T3 | b('L2'), CENTRE, 0, S_LSTICK, 0, 0, 0),                          # ZL: nothing (Z moved to L, L is on L)
        ])
        self.hand('styles: where the line is not understood', ('[pocket]\ndock style = n64\n[dock n64]\ndock style = n64\n[dock modern]\ndock style = n64\n'
                                                               '[dock]\ndock style = snes\n[all]\ndock style =\n' + sty, None), [
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # none of them counts: no player has a style
            (2, T3 | b('L1'), CENTRE, 0, S_LSTICK, 0, 0, 0),
        ])
        nu = self.c.file('[pocket]\ndock style = n64\n[dock n64]\ndock style = n64\n[dock modern]\ndock style = n64\n[dock]\ndock style = snes\n[all]\ndock style =\n' + sty)
        d = subprocess.run([self.c.exe, '-d', nu], capture_output=True, text=True, check=True).stdout.split('\n')[0]
        if not d.startswith('ok 6 bad 5 '): self.fail('HAND styles: the lines not understood are counted: %r, by hand "ok 6 bad 5"' % d)
        self.count('by hand', 1)
        # sticks = off: [all], [dock] and the player's only, and no option that reads a stick, wherever it comes from (a file, the menu)
        stk = '[dock]\nstick = L stick\nc buttons = R stick\nZ = ZL\n[dock modern]\nZ = ZL, ZR\nd-pad = L stick\n[p2]\nsticks = off\n[p3]\nsticks = off\ndock style = n64\n'
        self.hand('sticks off', (stk, None), [
            (1, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, 0, 0),               # player 2: the left stick moves nothing (Stick is D-pad)
            (1, T3 | b('left'), joy(0x05, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0), # its D-pad is the joystick (a USB pad's X at rest, 0x05: not read)
            (1, T3, joy(0x80, 0x80, 0xFF, 0x80), 0, S_LSTICK, 0, 0, 0),               # the right stick presses no C button
            (1, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # ZR is C-Up: not [dock modern]'s Z
            (1, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),            # [dock]'s Z on ZL
            (2, T3, joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, 0, 0, 0),               # player 3: off too, whatever its style
            (1, T2, 0, 0, 2 << 15 | 1 << 22 | 2 << 10 , 0, 0, 0),                    # a type 2 pad too; the menu's R stick, D-pad on the D-pad, C on L stick
            (1, T2 | b('up'), 0, 0, 2 << 15 | 1 << 22 | 2 << 10, N['DUP'], 0, 80),    # (the menu's D-pad D-pad stays, beside the joystick)
            (0, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),             # player 1, on, no style: its stick ([dock modern]'s d-pad is not its)
            (0, T3 | b('left'), CENTRE, 0, S_LSTICK, 0, 0, 0),                        # (and its own D-pad nothing: the menu's D-pad none)
            (1, T1 | b('up'), CENTRE, 0, S_LSTICK, 0, 0, 80),                         # player 2 on the Pocket's keys: as ever
        ])
        self.hand('sticks: the game\'s over default.pad\'s', (stk, '[all]\nsticks = on\n'), [
            (1, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),             # the game's [all] on beats default.pad's [p2] off: its stick again
        ])
        self.hand('sticks off with no other line', ('[p4]\nsticks = off\n', None), [
            (3, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK | 1 << 10, 0, 0, 0),     # the menu's L stick and C buttons R stick: neither
            (3, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # the buttons as v1.0.2
            (2, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),             # player 3: v1.0.2
        ])
        nu2 = self.c.file('[pocket]\nsticks = off\n[dock n64]\nsticks = off\n[all]\nsticks = no\n[dock]\nsticks = off\n')
        d = subprocess.run([self.c.exe, '-d', nu2], capture_output=True, text=True, check=True).stdout.split('\n')[0]
        if not d.startswith('ok 1 bad 3 '): self.fail('HAND sticks: the lines not understood are counted: %r, by hand "ok 1 bad 3"' % d)
        self.count('by hand', 1)
        self.hand('styles: a style alone is no profile', ('dock style = n64\n', None), [
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # v1.0.2: L is Z, ZL L
            (0, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),
            (0, T2 | b('L1'), 0, 0, S_LSTICK | 1 << 10, N['Z'], 0, 0),                # a type 2 pad sending no stick bytes: v1.0.2 too (no line for it)
        ])
        # a controller without sticks: [dock no sticks] instead of its style's section, then no option that reads a stick and, if C buttons was a stick, a key for
        # each C button no key presses: its own if free, else the first of ZR, Select, Y, X that is free, else its own, shared
        self.hand('no sticks: a C button\'s own key taken', ('[dock]\nc buttons = R stick\nC-Up = none\nC-Down = none\nA = A, ZR\nB = Select\n'
                                                              '[p1]\nsticks = off\n', None), [
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # ZR: free (A has A too), C-Up's, and no longer A's
            (0, T3 | b('A'), CENTRE, 0, S_LSTICK, N['A'], 0, 0),
            (0, T3 | b('select'), CENTRE, 0, S_LSTICK, N['B'] | N['CDOWN'], 0, 0),    # Select is B's only key, and ZR, Y, X the other C buttons' only: shared
            (0, T3 | b('B'), CENTRE, 0, S_LSTICK, 0, 0, 0),                           # (B moved to Select)
            (0, T3, joy(0x80, 0x80, 0x80, 0x00), 0, S_LSTICK, 0, 0, 0),               # the right stick: nothing
            (1, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['A'], 0, 0),                     # player 2, sticks on: ZR is A, C-Up on the right stick only
            (1, T3, joy(0x80, 0x80, 0x80, 0x00), 0, S_LSTICK, N['CUP'], 0, 0),
            (1, T3 | b('select'), CENTRE, 0, S_LSTICK, N['B'], 0, 0),
        ])
        self.hand('no sticks: the first free key of the table', ('[dock]\nc buttons = R stick\nC-Left = none\nZ = Y\nC-Up = ZR, L\n[p2]\nsticks = off\n', None), [
            (1, T3 | b('Y'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                     # Y is Z's only key: not C-Left's
            (1, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CLEFT'], 0, 0),                 # ZR is free (C-Up has L too): C-Left's
            (1, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # C-Up keeps L
            (0, T3 | b('R2'), CENTRE, 0, S_LSTICK, N['CUP'], 0, 0),                   # player 1, sticks on: as the file says
            (0, T3, joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, N['CLEFT'], 0, 0),
        ])
        self.hand('no sticks: [dock no sticks], and a type 2 pad, whatever it sends', ('[dock]\nc buttons = R stick\nC-Down = none\nstick = L stick\n'
                                                                                  '[dock no sticks]\nC-Down = L\nZ = ZL\n[p1]\nsticks = off\ndock style = modern\n'
                                                                                  '[dock modern]\nZ = R\n', None), [
            (0, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['CDOWN'], 0, 0),                 # [dock no sticks]: C-Down on L (so no key of the table for it)
            (0, T3 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0),
            (0, T3 | b('R1'), CENTRE, 0, S_LSTICK, N['R'], 0, 0),                     # not [dock modern], whatever player 1's style
            (0, T3 | b('select'), CENTRE, 0, S_LSTICK, 0, 0, 0),
            (0, T3 | b('up'), joy(0x80, 0x00, 0x80, 0x80), 0, S_LSTICK, 0, 0, 80),    # the D-pad is the joystick, the stick nothing
            (1, T2 | b('L1'), 0, 0, S_LSTICK, N['CDOWN'], 0, 0),                      # player 2's type 2 pad sending 0: no sticks
            (1, T2 | b('L1'), 0xFFFFFFFF, 0, S_LSTICK, N['CDOWN'], 0, 0),             # or all ones
            (1, T2 | b('L1'), CENTRE, 0, S_LSTICK, N['CDOWN'], 0, 0),                 # or centred stick bytes: a type 2 pad has no sticks, whatever it sends
            (1, T2 | b('L1'), joy(0x20, 0xE0, 0x80, 0x00), 0, S_LSTICK, N['CDOWN'], 0, 0),  # or any bytes: its sticks are not read
            (1, T3 | b('L1'), 0, 0, S_LSTICK, N['Z'] | N['CUP'], -80, 80),            # a type 3 pad sending 0: [dock], its sticks pushed (only "sticks = off" says)
            (1, T2, joy(0x80, 0x80, 0x80, 0x00), 0, S_LSTICK, 0, 0, 0),               # (its right stick up is nothing: no option reads a stick)
            (1, T2 | b('R2'), joy(0x80, 0x80, 0x80, 0x00), 0, S_LSTICK, N['CUP'], 0, 0),   # (C-Up is on ZR)
        ])
        # a type 2 pad with no profile for it (a file for the Pocket's keys only): v1.0.2's own mapping, which believes its stick bytes unless all 0 or all 1
        self.hand('a type 2 pad without a profile: v1.0.2', ('[pocket]\nZ = R\n', None), [
            (1, T2, joy(0x80, 0xFF, 0x80, 0x80), 0, S_LSTICK, 0, 0, -80),             # its left stick, down: read, as v1.0.2 reads it
            (1, T2 | b('left'), 0, 0, S_LSTICK, 0, -80, 0),                           # sending 0: the D-pad is the stick (the menu's D-pad None), as v1.0.2
        ])
        # swap sticks = on: after everything, Stick, C buttons and D-pad set to the L stick read the R stick and the reverse; not for a pad without sticks
        swp = '[p2]\nswap sticks = on\n[p3]\nswap sticks = ON\nsticks = off\n[dock]\nstick = L stick\nc buttons = R stick\n'
        self.hand('swap sticks', (swp, None), [
            (1, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, N['CLEFT'], 0, 0),      # player 2: its left stick is the C buttons
            (1, T3, joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, 0, -80, 0),             # its right stick the joystick
            (0, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),             # player 1: as the file says
            (2, T3 | b('left'), joy(0x80, 0x80, 0x00, 0x80), 0, S_LSTICK, 0, -80, 0), # player 3, sticks off too: the D-pad, no stick
            (1, T1 | b('up'), CENTRE, 0, S_LSTICK, 0, 0, 80),                         # player 2 on the Pocket's keys: as ever
        ])
        self.hand('swap sticks alone: the menu\'s settings swapped', ('[p4]\nswap sticks = on\n', None), [
            (3, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK | 1 << 10, N['CLEFT'], 0, 0),   # the menu's L stick and C buttons R stick, swapped
            (3, T3, joy(0x80, 0x80, 0x80, 0x00), 0, 2 << 22, N['DUP'], 0, 0),               # the menu's D-pad L stick reads the right stick
            (3, T3 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),                           # the buttons as v1.0.2
            (2, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),                   # player 3: v1.0.2
        ])
        self.hand('swap sticks: the game\'s over default.pad\'s', ('[p2]\nswap sticks = on\n', '[all]\nswap sticks = off\n'), [
            (1, T3, joy(0x00, 0x80, 0x80, 0x80), 0, S_LSTICK, 0, -80, 0),
        ])
        nu3 = self.c.file('[pocket]\nswap sticks = on\n[dock modern]\nswap sticks = on\n[dock]\nswap sticks = yes\n[all]\nswap sticks = on\n')
        d = subprocess.run([self.c.exe, '-d', nu3], capture_output=True, text=True, check=True).stdout.split('\n')
        if not d[0].startswith('ok 1 bad 3 ') or d[-2] != 'swap sticks on on on on':
            self.fail('HAND swap sticks: the lines not understood are counted: %r %r, by hand "ok 1 bad 3", all on' % (d[0], d[-2]))
        self.count('by hand', 1)
        # an N64-shaped pad without sticks: the page's two examples, default.pad's "sticks = off" and a game's [dock no sticks] with C-Left and C-Right on L and R
        n64ex = re.findall(r'```\n(.*?)```', re.search(r'\*\*An N64-shaped controller without sticks\*\*.*?### ', DOC, re.S).group(0), re.S)
        if len(n64ex) != 2: self.fail('HAND page example: an N64-shaped pad without sticks: two examples, not %d' % len(n64ex))
        self.hand('page example: an N64-shaped pad without sticks', ('[dock]\nstick = L stick\nc buttons = R stick\nZ = ZL\nC-Up = none\n' + n64ex[0], n64ex[1]), [
            (2, T3 | b('L1'), CENTRE, 0, 0, N['CLEFT'], 0, 0),                        # player 3 (sticks off): L is C-Left
            (2, T3 | b('R1'), CENTRE, 0, 0, N['CRIGHT'], 0, 0),                       # R is C-Right
            (2, T3 | b('R2'), CENTRE, 0, 0, N['CUP'], 0, 0),                          # ZR C-Up (the rule), Select C-Down
            (2, T3 | b('select'), CENTRE, 0, 0, N['CDOWN'], 0, 0),
            (2, T3 | b('Y'), CENTRE, 0, 0, 0, 0, 0),                                  # Y and X nothing
            (2, T3 | b('left'), CENTRE, 0, 0, 0, -80, 0),                             # the D-pad the joystick
            (1, T2 | b('L1'), 0, 0, 0, N['CLEFT'], 0, 0),                             # player 2, a type 2 pad sending no stick bytes: the same
            (0, T3 | b('L1'), CENTRE, 0, 0, 0, 0, 0),                                 # player 1, with sticks: L1 nothing (Z on ZL, L not on it)
            (0, T3 | b('R1'), CENTRE, 0, 0, N['R'], 0, 0),                            # and R is R: the game's section is not for it
        ])
        self.hand('page example: default.pad\'s "sticks = off" alone', ('[dock]\nstick = L stick\nc buttons = R stick\nZ = ZL\nC-Up = none\n' + n64ex[0], None), [
            (2, T3 | b('R1'), CENTRE, 0, 0, N['R'], 0, 0),                            # player 3: R is still R in every game without a file
            (2, T3 | b('L1'), CENTRE, 0, 0, 0, 0, 0),
        ])
        # review 2, LOW: a number with a sign, or two numbers, is not understood (it was read as 70 and 15); "070" is 70, "75" is too much. Each player's
        # dead zone is worked out here by hand as the menu's value the line stands for, and the mapping is then pad_test.spec's with that value
        dz = (None, 'dead zone = -70\nstick dead zone = 1%5\ndead zone = 0025\n[p2]\ndead zone = 070 %\n[p3]\ndead zone = 75\n[p4]\ndead zone = 0\n')
        cases = [(p, T3, joy(0xC0, 0x80, 0x80, 0x80), 0, S_LSTICK | 3 << 5) for p in range(4)]
        menu_dz = [3, 15, 3, 1]                          # player 1: none of its lines (four digits: not understood; the menu's 10 %), 2: 70 % (15), 3: 75 not understood (10 %), 4: 0 % (1)
        want = [spec(T3, c[2], 0, S_LSTICK | z << 5) for c, z in zip(cases, menu_dz)]
        got = self.c.run(cases, None, self.c.file(dz[1]))
        for c, gt, w in zip(cases, got, want):
            sp = expected([parse(dz[1])], *c)
            if gt != w or sp != w: self.fail('HAND dead zone %s: C %s, spec %s, by hand %s' % (c, gt, sp, w))
        self.count('by hand', len(cases))
        # review 2, H1 / LOW: a file over 16 KiB is not used at all (no cut tail parsed as the file's end); 16 KiB exactly is
        line = 'Z = ZL\n'
        fit = '#' * (FILE_MAX - len(line) - 1) + '\n' + line
        big = '#' * (FILE_MAX - len(line)) + '\n' + line
        cut = '#' * (FILE_MAX - 5) + '\nZ = L2\n'             # (the 16 KiB boundary inside "Z = L2": all or nothing, never "Z = L")
        assert len(fit) == FILE_MAX and len(big) == FILE_MAX + 1
        self.hand('16 KiB exactly', (fit, None), [(0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['Z'] | N['L'], 0, 0)])
        self.hand('over 16 KiB', (big, None), [(0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0)])
        self.hand('over 16 KiB, cut in a line', (None, cut), [(0, T1 | b('L1'), CENTRE, 0, S_LSTICK, N['Z'], 0, 0),
                                                               (0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0)])
        self.hand('a big file and a good one', (big, 'A = B\n'), [(0, T1 | b('L2'), CENTRE, 0, S_LSTICK, N['L'], 0, 0),
                                                                   (0, T1 | b('B'), CENTRE, 0, S_LSTICK, N['A'] | N['B'], 0, 0)])

    # review 2, M2: no profile keeps the player in the GameShark picker: the Start key always plays
    def picker(self):
        traps = ['[p1]\nStart = none\nB = none\nstart macro = none\n', '[pocket]\nC-Up = Start\nstart macro = C-Down + C-Up\n',
                 'Start = ZR\nA = Start\nB = Start\n', '[dock]\nStart = none\n[pocket]\nStart = Select\n']
        n = 0
        for t in traps:
            cases = []
            for typ in (T1, T3):
                for combo in range(0, 1 << 12, 7):            # (the other keys, a sample of their combinations)
                    keys = typ | b('start') | sum(1 << bit for i, bit in enumerate((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)) if combo >> i & 1)
                    for s1 in (S_LSTICK, S_LSTICK | 14, 12):
                        cases.append((0, keys, CENTRE, 0, s1))
            got = self.c.run(cases, None, self.c.file(t), opts=['-P'])
            for c, g in zip(cases, got):
                if not g & GP_START: self.fail('PICKER %r: keys %08x set1 %08x: no "play" (%x)' % (t, c[1], c[4], g))
            n += len(cases)
        self.count('the picker', n)

    # 2. the page's example ---------------------------------------------------------------------------------------------------------------------
    def doc_example(self):
        ex = re.search(r'### The file\n\n```\n(.*?)```', DOC, re.S).group(1)
        prof = parse(ex)
        m0, m1 = MENU_DEFAULT
        # the handheld (the menu at its defaults): every N64 button but L, and no N64 D-pad, with the keys the handheld has; Start is Select + Start
        reach = 0
        cases = []
        for n in range(1, 3):
            for combo in itertools.combinations(HANDHELD_KEYS, n):
                cases.append((0, T1 | b(*combo), 0, m0, m1))
        got = self.c.run(cases, self.c.file(ex))
        for c, g in zip(cases, got):
            if g != expected([prof], *c): self.fail('DOC EXAMPLE handheld %08x: C %s, spec %s' % (c[1], g, expected([prof], *c)))
            reach |= g[0]
        want = sum(N[x] for x in ('A', 'B', 'Z', 'R', 'START', 'CUP', 'CDOWN', 'CLEFT', 'CRIGHT'))
        if reach != want: self.fail('DOC EXAMPLE handheld: the buttons reached %04x, the page says %04x (every button but L and the D-pad)' % (reach, want))
        self.count('the page\'s example', len(cases))
        self.hand('page example', (ex, None), [
            (0, T1 | b('select', 'start'), 0, m0, m1, N['START'], 0, 0),               # the handheld: Select + Start is Start
            (0, T1 | b('start'), 0, m0, m1, N['CUP'], 0, 0),                           # Start alone is C-Up
            (0, T1 | b('up'), 0, m0, m1, 0, 0, 80),                                    # the D-pad is the joystick
            (0, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, 0, 0, 80),                    # the Dock: the left stick is the joystick (stick = L stick)
            (0, T3 | b('up'), CENTRE, m0, m1, N['DUP'], 0, 0),                         # its D-pad the N64's D-pad, not the joystick
            (0, T3 | b('L2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # Z on ZL
            (1, T3 | b('L1'), CENTRE, m0, m1, N['L'], 0, 0),                           # L on L
            (0, T3, joy(0x80, 0x80, 0xFF, 0x80), m0, m1, N['CRIGHT'], 0, 0),           # the right stick: C buttons
            (0, T3 | b('start'), CENTRE, m0, m1 | 14, N['START'], 0, 0),               # Start plain, whatever the menu's macro
            (2, T3 | b('R1', 'A'), CENTRE, 1 << 10, m1, N['R'] | N['A'], 0, 0),       # R plain, whatever the menu's modifier
            (0, T3 | b('R2'), CENTRE, m0, m1, N['CUP'], 0, 0),                         # C-Up still on ZR
        ])

    def doc_styles(self):
        sec = re.search(r'### Two kinds of Dock controller\n(.*?)\n## ', DOC, re.S).group(1)
        blocks = re.findall(r'```\n(.*?)```', sec, re.S)
        ex, ns = blocks[0], blocks[1]
        m0, m1 = MENU_DEFAULT
        usb = joy(0x03, 0x80, 0x03, 0x80)                                              # (a USB pad's X bytes at rest)
        self.hand('page example: Dock styles', (ex, None), [
            (0, T3, joy(0x80, 0x80, 0x00, 0x80), m0, m1, 0, -80, 0),                  # player 1, modern: the right stick is the joystick
            (0, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, N['CUP'], 0, 0),              # the left stick the C buttons
            (0, T3 | b('R2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # Z on both triggers ([dock])
            (1, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, 0, 0, 80),                    # player 2, n64 (no [dock n64]: [dock] alone): the left stick the joystick
            (1, T3, joy(0x80, 0x80, 0x80, 0x00), m0, m1, N['CUP'], 0, 0),              # the right stick the C buttons
            (1, T3 | b('L1'), CENTRE, m0, m1, N['L'], 0, 0),                           # L on L
            (1, T3 | b('L2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # Z on ZL
            (1, T3 | b('R2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # and ZR: no longer C-Up
            (2, T3 | b('R2'), usb, m0, m1, N['CUP'], 0, 0),                            # player 3, sticks off: C-Up on ZR again, not Z
            (2, T3 | b('L2'), usb, m0, m1, N['Z'], 0, 0),                              # Z on ZL
            (2, T3 | b('left'), usb, m0, m1, 0, -80, 0),                               # the D-pad the joystick
            (2, T3, joy(0x80, 0x80, 0x80, 0x00), m0, m1, 0, 0, 0),                     # the sticks nothing
            (3, T3 | b('R2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # player 4, no style: [dock]
            (3, T2 | b('R2'), 0, m0, m1, N['CUP'], 0, 0),                              # its pad reported without sticks, sending none: C-Up on ZR
            (1, T1 | b('L1'), CENTRE, m0, m1, N['Z'], 0, 0),                           # the Pocket's keys: none of it
        ])
        self.hand('page example: without sticks', (ex + ns, None), [
            (2, T3 | b('R1'), usb, m0, m1, N['CUP'], 0, 0),                            # player 3: C-Up on R
            (2, T3 | b('R2'), usb, m0, m1, N['R'], 0, 0),                              # R on ZR
            (2, T3 | b('L2'), usb, m0, m1, N['Z'], 0, 0),                              # Z on ZL
            (0, T3 | b('R1'), CENTRE, m0, m1, N['R'], 0, 0),                           # player 1, with sticks: R on R
        ])

    # 3. no profile -----------------------------------------------------------------------------------------------------------------------------
    def no_profile(self):
        rng = self.rng
        words = list(pad_test.words(rng))
        self.sets = list(pad_test.settings())
        base = [(rng.randrange(4), k, j, s0, s1) for k, j in words for s0, s1 in rng.sample(self.sets, 4) + [(0, 0)]]
        n = self.against_spec('no file', (None, None), base)
        for i in range(0, len(base), 997):              # (and the spec's own: v1.0.2 itself)
            if expected([], *base[i]) != spec(*base[i][1:]): self.fail('SPEC no profile is not v1.0.2: %s' % (base[i],))
        for label, text in (('empty', ''), ('comments', '# nothing\n; nothing\n\n   \n'), ('styles only', '[p1]\ndock style = n64\n[dock]\ndock style = modern\n'),
                            ('not understood', '[nowhere]\nZ = ZL\n[dock]\nZ = W\nstick = up\nfoo\ndead zone = -10\nA = none, B\n')):
            n += self.against_spec(label, (text, None), base[::7])
            n += self.against_spec(label + ' (the game\'s)', (None, text), base[3::11])
        self.count('without a profile', n)

    # 4. random profiles ------------------------------------------------------------------------------------------------------------------------
    def rnd_profile(self):
        rng = self.rng
        btn_names = ['A', 'B', 'Z', 'L', 'R', 'Start', 'C-Up', 'C-Down', 'C-Left', 'C-Right', 'c up', 'C_RIGHT', 'cdown', 'c-d-o-w-n']
        key_names = ['A', 'B', 'X', 'Y', 'L', 'R', 'ZL', 'ZR', 'Select', 'Start', 'none', 'L1', 'r2', 'z l', 'W', '', 'NONE']
        set_vals = {'stick': ['D-pad', 'L stick', 'R stick', 'none', 'up'], 'd-pad': ['none', 'D-pad', 'L stick', 'R stick', 'x'],
                    'c buttons': ['none', 'D-pad', 'L stick', 'R stick'], 'r modifier': ['none', 'Face C buttons', 'face', 'half', 'Joystick half press', 'full'],
                    'R as modifier': ['face', 'none'], 'start macro': ['none', 'C-Down + C-Up', 'C-Up+C-Down', 'C-Left + C-Right', 'C-Down + C-Left',
                                                                       'C-Down + C-Right', 'C-Up + C-Left', 'C-Up + C-Right', 'Select + Start', 'start+select',
                                                                       'C-Up + C-Up', 'C-Up', 'C-Up + C-Down + C-Left'],
                    'dead zone': ['0', '10%', '25', '70 %', ' 35 % ', '75', '7', '010', 'ten', '-10', '1 5', '1%5', '+10', '%10', '1000', '10%%', '0025', '025'],
                    'stick dead zone': ['30'], 'deadzone': ['5'], 'rasmodifier': ['half'], 'r_modifier': ['face']}
        lines = []
        if rng.random() < .2: lines.append('\ufeff# a profile')
        for _ in range(rng.randrange(1, 14)):
            r = rng.random()
            if r < .2:
                lines.append('[%s]' % rng.choice(['pocket', 'dock', 'all', 'p1', 'p2', 'p3', 'p4', 'Dock', ' pocket ', 'P 3', 'p_2', 'handheld', 'nowhere', '',
                                                  'dock] [pocket', 'p5', 'do\x01ck', 'dock n64', 'dock modern', 'Dock N64', 'dock-modern', 'dock n 64',
                                                  'dock snes', 'dockn64', 'n64', 'modern', 'dock n64 modern', 'dock no sticks',
                                                  'Dock No-Sticks', 'docknosticks', 'dock nostick', 'no sticks'])
                             + rng.choice(['', '', '', ' Z = ZL', ' stick = R stick', '  C-Up = Start', ' junk']))
            elif r < .6:
                ks = rng.sample(key_names, rng.choice((1, 1, 1, 2, 3)))
                lines.append('%s = %s' % (rng.choice(btn_names), rng.choice((',', ' , ', ',', ' / ')).join(ks)))
            elif r < .9:
                s = rng.choice(list(set_vals))
                lines.append('%s=%s' % (s, rng.choice(set_vals[s])))
            elif r < .94: lines.append('# ' + rng.choice(btn_names) + ' = ZL')
            elif r < .96: lines.append('%s = %s' % (rng.choice(['dock style', 'Dock Style', 'dock_style', 'style', 'dockstyle']),
                                                    rng.choice(['n64', 'modern', 'N64', 'Modern', 'n 64', 'xbox', '', 'n64, modern'])))
            elif r < .97: lines.append('%s = %s' % (rng.choice(['sticks', 'Sticks', 'stick s', 'stick']), rng.choice(['off', 'on', 'OFF', 'o n', 'no', ''])))
            elif r < .98: lines.append('%s = %s' % (rng.choice(['swap sticks', 'Swap_Sticks', 'swapsticks', 'swap', 'swap stick']), rng.choice(['on', 'off', 'ON', 'yes', ''])))
            else: lines.append(rng.choice(['garbage', 'Z', '= ZL', 'Z = ZL # comment', 'Z = ZL ; comment', 'stick = L stick   ', 'Z = ZL\x00junk', 'A =\x7fB',
                                           'Z = ZL = L', '\tZ\t=\tZL\t', 'Z = ZL\x0b']))
        eol = rng.choice(('\n', '\r\n', '\r'))
        return eol.join(lines) + (eol if rng.random() < .7 else '')

    def random_cases(self, n):
        rng = self.rng
        sticks = [CENTRE, 0, 0xFFFFFFFF, joy(0xFF, 0x80, 0x80, 0x80), joy(0x80, 0x00, 0x30, 0xD0), joy(0x20, 0xE0, 0xFF, 0x00), joy(0xA0, 0x60, 0x80, 0x80)]
        cases = []
        for _ in range(n):
            typ = rng.choice((0, 1, 1, 2, 2, 3, 3, 4))
            k = typ << 28 | rng.getrandbits(16) & ~(1 << 12 | 1 << 13) if rng.random() < .5 else typ << 28 | rng.choice([0] + [1 << x for x in K.values()])
            s0, s1 = rng.choice(self.sets) if rng.random() < .7 else (rng.getrandbits(32), rng.getrandbits(32))
            cases.append((rng.randrange(4), k, rng.choice(sticks) if rng.random() < .7 else rng.getrandbits(32), s0, s1))
        return cases

    def random(self):
        n = 0
        for i in range(1500):
            two = i % 3 == 2
            texts = (self.rnd_profile(), self.rnd_profile()) if two else (self.rnd_profile(), None) if i % 3 else (None, self.rnd_profile())
            n += self.against_spec('random %d%s' % (i, ' (two files)' if two else ''), texts, self.random_cases(200))
        self.count('with random profiles', n)

    # 5. the controller database -------------------------------------------------------------------------------------------------------------
    @staticmethod
    def hdr(ident, rev=0, crc=bytes(8)):
        h = bytearray(64); h[0:4] = b'\x807\x12\x40'; h[0x10:0x18] = crc; h[0x3B:0x3F] = ident.encode(); h[0x3F] = rev
        return bytes(h)

    def db_case(self, label, dbtext, h, texts, cases, by_hand=True):
        """cases (player, keys, joy, set0, set1[, button, x, y]) with the database `dbtext`, the header `h` and the files texts (default.pad, the game's)"""
        dbf = self.c.file(dbtext, 'db%d.txt' % self.c.n)
        d, g = (self.c.file(t) if t is not None else None for t in texts)
        profs = [file_prof(t) if t is not None else None for t in texts]
        line = db_line(dbtext, h) if use_db(profs) else None
        got = self.c.run([c[:5] for c in cases], d, g, opts=['-B', dbf, '-H', h.hex()])
        for c, gt in zip(cases, got):
            w = expected([p for p in profs if p], *c[:5], db=line)
            want = tuple(c[5:]) if by_hand else w
            if gt != want or w != want:
                self.fail('DATABASE %s %s: C %s, spec %s%s' % (label, tuple('%x' % x for x in c[:5]), gt, w, ', by hand %s' % (want,) if by_hand else ''))
        self.count('database by hand' if by_hand else 'with random databases', len(cases))

    def database(self):
        H = self.hdr
        on = 'database = on\n'
        M = S_LSTICK
        # opt-in: no "database = on", no line; either file's; the game's file over default.pad's
        DB = 'NSM? [dock] Z = ZL | L = L\n'
        for label, texts, want in (('no file', (None, None), N['L']), ('no "database ="', ('A = A\n', None), N['L']),
                                   ('default.pad on', (on, None), N['Z']), ('the game on', (None, on), N['Z']),
                                   ('default on, the game off', (on, 'database = off\n'), N['L']), ('default off, the game on', ('database = off\n', on), N['Z']),
                                   ('on, under an unknown section', ('[nowhere]\n' + on, None), N['L']), ('database = yes', ('database = yes\n', None), N['L'])):
            self.db_case('opt-in: ' + label, DB, H('NSME'), texts, [(1, T3 | b('L2'), CENTRE, 0, M, want, 0, 0)])
        # review 2, M3: a selector that is not well formed makes the whole line one that is skipped (it matched by its ID alone, and its "[dock]" was lost)
        m3 = 'NSM? crc = FFFFFFFFFFFFFFFF [dock] Z=ZL | Start=none\nNSME B=X\n'
        self.db_case('M3 crc with spaces', m3, H('NSME'), (on, None), [
            (1, T3 | b('L2'), CENTRE, 0, M, N['L'], 0, 0),                             # not the first line's Z on ZL
            (0, T1 | b('start'), CENTRE, 0, M, N['START'], 0, 0),                      # nor its Start = none
            (0, T1 | b('X'), CENTRE, 0, M, N['B'] | N['CRIGHT'], 0, 0),               # the second line: X is B (and C-Right, which keeps its key)
        ])
        # review 3, F6: an ID with no profile (a forgotten line, a bare "????") is not understood, so it does not stand in the way of the lines after it; ";"
        # ends a database line as "#" does (not only its part up to the next "|")
        for blank in ('NSME', 'NSME   # TODO', '????', 'NSME crc=0123456789ABCDEF', 'NSME | |', 'NSME [dock]'):
            self.db_case('no profile %r' % blank, blank + '\nNSM? [dock] Z = ZL | L = L\n', H('NSME', crc=bytes.fromhex('0123456789ABCDEF')), (on, None), [
                (1, T3 | b('L2'), CENTRE, 0, M, N['Z'], 0, 0)])                      # the second line's Z on ZL (and L on L)
        self.db_case('";" ends the line', 'NSME [dock] Z = ZL ; L = L | L = L\n', H('NSME'), (on, None), [
            (1, T3 | b('L2'), CENTRE, 0, M, N['Z'] | N['L'], 0, 0)])                  # Z on ZL, and L keeps ZL: "| L = L" is in the comment
        # review 3, F5: the database's dead zone counts while the menu's is at its default, 10 % (code 3), or not yet written by the Pocket (0); not at 20 %
        dz_db = 'NSME [dock] dead zone = 40\n'
        st = joy(0x80 + 40, 0x80, 0x80, 0x80)                                         # (a stick a little off centre: inside 40 %, outside 10 % and 20 %)
        for menu_code, used in ((3, True), (0, True), (5, False)):
            c = (1, T3, st, 0, M | menu_code << 5)
            got = self.c.run([c], self.c.file(on), opts=['-B', self.c.file(dz_db), '-H', H('NSME').hex()])[0]
            want = spec(T3, st, 0, M | (9 if used else menu_code) << 5)              # (40 % is code 9)
            w = expected([file_prof(on)], *c, db=db_line(dz_db, H('NSME')))
            if got != want or w != want: self.fail('DATABASE dead zone, menu code %d: C %s, spec %s, by hand %s' % (menu_code, got, w, want))
            self.count('database by hand', 1)
        for bad in ('rev = 1', 'rev=-1', 'rev=1,', 'rev=0001', 'REV', 'revision=1', 'crc=0123', 'crc=0123456789ABCDEFG', 'crc=012345678 9ABCDEF0', 'CRC:0123456789ABCDEF'):
            self.db_case('malformed %r' % bad, 'NSME %s [dock] Z = ZL\nNSM? [dock] L = L\n' % bad, H('NSME', rev=1), (on, None), [
                (1, T3 | b('L2'), CENTRE, 0, M, 0, 0, 0),                              # the second line (ZL is nothing: L is on L), never the first
                (1, T3 | b('L1'), CENTRE, 0, M, N['Z'] | N['L'], 0, 0)])
        for bad in ('[dock] Z = ZL | foo = bar', '[dock] Z = ZL | [nowhere] A = B', '[dock] Z = ZL | dead zone = -5', '[dock] Z = ZL | database = off',
                    '[dock] Z = ZL | Z', '[dock] Z = ZL\x00| A = B', '[dock] Z = ZL | stick = L stick\x01'):
            self.db_case('a profile not wholly understood %r' % bad, 'NSME %s\nNSM? [dock] L = L\n' % bad, H('NSME'), (None, on), [
                (1, T3 | b('L2'), CENTRE, 0, M, 0, 0, 0)])
        self.db_case('rev= and crc= by hand', 'NSME crc=0123456789ABCDEF -\nNSME rev=1,2 [pocket] C-Up = Select\nnsm? [pocket] A = B\n', H('NSME'), (on, None), [
            (0, T1 | b('B'), CENTRE, 0, M, N['A'] | N['B'], 0, 0)])                   # the "?" line (lower case matches)
        self.db_case('rev=', 'NSME crc=0123456789ABCDEF -\nNSME rev=1,2 [pocket] C-Up = Select\nnsm? [pocket] A = B\n', H('NSME', rev=2), (on, None), [
            (0, T1 | b('select'), CENTRE, 0, M, N['CUP'] | N['CDOWN'], 0, 0), (0, T1 | b('B'), CENTRE, 0, M, N['B'], 0, 0)])
        self.db_case('crc= "-"', 'NSME crc=0123456789ABCDEF -\nNSME rev=1,2 [pocket] C-Up = Select\nnsm? [pocket] A = B\n',
                     H('NSME', rev=2, crc=bytes.fromhex('0123456789abcdef')), (on, None), [
            (0, T1 | b('select'), CENTRE, 0, M, N['CDOWN'], 0, 0), (0, T1 | b('B'), CENTRE, 0, M, N['B'], 0, 0)])   # the hack: nothing, and the search ends
        # a database over 64 KiB is not used at all (no line cut at the boundary read as the file's end)
        big = '#' * (DB_MAX - 11) + '\nNSME A = B\n'
        self.db_case('over 64 KiB', big, H('NSME'), (on, None), [(0, T1 | b('B'), CENTRE, 0, M, N['B'], 0, 0)])
        fit = '#' * (DB_MAX - 12) + '\nNSME A = B\n'
        assert len(big) == DB_MAX + 1 and len(fit) == DB_MAX
        self.db_case('64 KiB exactly', fit, H('NSME'), (on, None), [(0, T1 | b('B'), CENTRE, 0, M, N['A'] | N['B'], 0, 0)])
        # review 2, M5: the line fills in what you left alone -- a button your files set, an option your files set or the menu has changed, are yours
        DB5 = 'NSM? [dock] Z = ZL | stick = L stick | start macro = none | c buttons = R stick\n'
        self.db_case('M5: the menu\'s options', DB5, H('NSMJ'), (on, None), [
            (1, T3, joy(0x80, 0x00, 0x80, 0x80), 0, 0, 0, 0, 80),                     # menu Stick at its default (D-pad): the line's L stick
            (1, T3, joy(0x80, 0x80, 0x00, 0x80), 0, 2 << 15, N['CLEFT'], -80, 0),     # menu Stick R stick (changed): the menu's (and the line's C buttons)
            (1, T3 | b('select', 'R2'), CENTRE, 0, M | 14, N['START'], 0, 0),         # menu Start macro C-Down + C-Up (changed): the macro stays
            (1, T3 | b('start'), CENTRE, 0, M, N['START'], 0, 0),
            (1, T3, joy(0x80, 0x80, 0xFF, 0x80), 0, M, N['CRIGHT'], 0, 0),            # C buttons at the default (none): the line's R stick
            (1, T3, joy(0x80, 0x80, 0xFF, 0x80), 0, M | 3 << 10, 0, 0, 0),            # C buttons D-pad (changed): the menu's (the stick does nothing)
        ])
        self.db_case('M5: your files', DB5, H('NSMJ'), (on + '[all]\nZ = R\n[p2]\nc buttons = none\n', None), [
            (0, T3 | b('R1'), CENTRE, 0, M, N['Z'] | N['R'], 0, 0),                   # default.pad's Z (in [all]) over the line's [dock] Z = ZL
            (0, T3 | b('L2'), CENTRE, 0, M, N['L'], 0, 0),                             # so ZL is L
            (0, T3, joy(0x80, 0x80, 0xFF, 0x80), 0, M, N['CRIGHT'], 0, 0),            # player 1's C buttons: the line's
            (1, T3, joy(0x80, 0x80, 0xFF, 0x80), 0, M, 0, 0, 0),                       # player 2's: default.pad's none
        ])
        self.db_case('M5: the game file over the line', DB5, H('NSMJ'), (on, '[p1]\nZ = L\nstart macro = C-Left + C-Right\n'), [
            (0, T3 | b('L1'), CENTRE, 0, M, N['Z'], 0, 0),
            (0, T3 | b('X', 'Y'), CENTRE, 0, M, N['START'], 0, 0),
            (1, T3 | b('L2'), CENTRE, 0, M, N['Z'] | N['L'], 0, 0),                   # player 2: the line's Z on ZL (and L keeps ZL)
        ])
        # the page's database example, as written there, with "database = on" in default.pad: the handheld reaches every button but L and the D-pad
        ex = re.search(r'### The controller database.*?```\n(.*?)```', DOC, re.S).group(1)
        m0, m1 = MENU_DEFAULT
        for ident, rev in (('NSME', 0), ('NSMJ', 0), ('NZLE', 0), ('NZLP', 1)):
            cases = [(0, T1 | b(*combo), 0, m0, m1) for n in (1, 2) for combo in itertools.combinations(HANDHELD_KEYS, n)]
            self.db_case('page example %s' % ident, ex, H(ident, rev), (on, None), cases, by_hand=False)
            got = self.c.run(cases, self.c.file(on), opts=['-B', self.c.file(ex), '-H', H(ident, rev).hex()])
            reach = 0
            for g in got: reach |= g[0]
            want = sum(N[x] for x in ('A', 'B', 'Z', 'R', 'START', 'CUP', 'CDOWN', 'CLEFT', 'CRIGHT'))
            if reach != want: self.fail('DATABASE page example %s: the handheld reaches %04x, not every button but L and the D-pad (%04x)' % (ident, reach, want))
        self.db_case('page example', ex, H('NSME'), (on, None), [
            (0, T1 | b('select', 'start'), 0, m0, m1, N['START'], 0, 0),               # Super Mario 64 on the handheld: Select + Start is Start
            (0, T1 | b('start'), 0, m0, m1, N['CUP'], 0, 0),                           # Start alone C-Up
            (1, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, 0, 0, 80),                    # the Dock: the left stick
            (1, T3 | b('L2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # Z on ZL
            (1, T3, joy(0x80, 0x80, 0xFF, 0x80), m0, m1, N['CRIGHT'], 0, 0),           # C buttons on the right stick
        ])
        self.db_case('page example, the hack', ex, H('NSME', crc=bytes.fromhex('0123456789ABCDEF')), (on, None), [
            (1, T3 | b('L2'), CENTRE, m0, m1, N['L'], 0, 0)])                          # its crc= line: nothing
        self.db_case('page example, OoT 1.1', ex, H('NZLE', 1), (on, None), [(1, T3 | b('up'), CENTRE, m0, m1, N['DUP'], 0, 0)])
        self.db_case('page example, OoT 1.2', ex, H('NZLE', 2), (on, None), [(1, T3 | b('up'), CENTRE, m0, m1, 0, 0, 80)])    # not rev=0,1: no line
        # the Dock styles: a line's [dock n64] and [dock modern] parts are for the players whose style the files make it; a line cannot set a style
        DBS = 'NSME dock style = n64 | [dock] Z = R\nNSME [p2] dock style = modern | [dock] Z = R\nNSME [p3] sticks = off | [dock] Z = R\nNSME [p4] swap sticks = on | [dock] Z = R\nNSME [dock n64] L = L | Z = ZL | [dock modern] Z = ZL, ZR | C-Up = none\n'
        self.db_case('styles', DBS, H('NSME'), (on + '[p1]\ndock style = n64\n[p3]\ndock style = modern\n', None), [
            (0, T3 | b('L1'), CENTRE, 0, M, N['L'], 0, 0),                             # player 1, n64: the line's [dock n64] L on L (lines 1 and 2 passed over)
            (0, T3 | b('L2'), CENTRE, 0, M, N['Z'], 0, 0),                             # and Z on ZL
            (0, T3 | b('R2'), CENTRE, 0, M, N['CUP'], 0, 0),                           # ZR still C-Up
            (1, T3 | b('R2'), CENTRE, 0, M, N['CUP'], 0, 0),                           # player 2, no style (the line's is not counted): neither part
            (1, T3 | b('L1'), CENTRE, 0, M, N['Z'], 0, 0),
            (2, T3 | b('R2'), CENTRE, 0, M, N['Z'], 0, 0),                             # player 3, modern: Z on ZR, no longer C-Up
            (2, T3 | b('L1'), CENTRE, 0, M, 0, 0, 0),                                  # L1: nothing (Z moved off it; the line's L = L is n64's)
            (0, T1 | b('L1'), CENTRE, 0, M, N['Z'], 0, 0),                             # the Pocket's keys: none of it
        ])
        DBK = 'NSME [dock] stick = L stick | c buttons = R stick | Z = ZL | [dock modern] Z = ZL, ZR | C-Up = none\n'
        self.db_case('sticks off: the line\'s [dock] only, no stick option', DBK, H('NSME'), (on + '[p2]\nsticks = off\n', None), [
            (1, T3, joy(0x00, 0x80, 0xFF, 0x80), 0, 0, 0, 0, 0),                       # player 2: neither the line's L stick nor its C buttons on the R stick
            (1, T3 | b('left'), joy(0x05, 0x80, 0x80, 0x80), 0, 0, 0, -80, 0),         # the D-pad is the joystick
            (1, T3 | b('R2'), CENTRE, 0, 0, N['CUP'], 0, 0),                           # not the line's [dock modern]
            (1, T3 | b('L2'), CENTRE, 0, 0, N['Z'] | N['L'], 0, 0),                    # its [dock] Z on ZL
            (0, T3, joy(0x00, 0x80, 0xFF, 0x80), 0, 0, N['CRIGHT'], -80, 0),           # player 1: the line's sticks
        ])
        self.db_case('styles: the files over the line, per style', DBS, H('NSME'), (on + '[dock n64]\nZ = A\n', '[all]\ndock style = n64\n'), [
            (2, T3 | b('A'), CENTRE, 0, M, N['Z'] | N['A'], 0, 0),                     # player 3, n64 (the game's [all]): default.pad's Z on A, not the line's ZL
            (2, T3 | b('L1'), CENTRE, 0, M, N['L'], 0, 0),                             # the line's L on L, which no file sets
        ])
        ex2 = re.search(r'### The controller database.*?```\n.*?```.*?```\n(.*?)```', DOC, re.S).group(1)
        self.db_case('page example, the Dock styles', ex2, H('NDNE'), (on + '[p1]\ndock style = modern\n[p2]\ndock style = n64\n[p3]\nsticks = off\n', None), [
            (0, T3, joy(0x80, 0x80, 0x00, 0x80), m0, m1, 0, -80, 0),                   # player 1, modern: the right stick the joystick
            (0, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, N['CUP'], 0, 0),              # the left stick the C buttons
            (1, T3, joy(0x80, 0x00, 0x80, 0x80), m0, m1, 0, 0, 80),                    # player 2, n64: [dock] alone, the left stick the joystick
            (1, T3 | b('R2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # Z on ZR too
            (2, T3 | b('R2'), joy(0x03, 0x80, 0x03, 0x80), m0, m1, N['CUP'], 0, 0),    # player 3, without sticks: C-Up on ZR
            (2, T3 | b('left'), joy(0x03, 0x80, 0x03, 0x80), m0, m1, 0, -80, 0),       # the D-pad the joystick
            (3, T3 | b('R2'), CENTRE, m0, m1, N['Z'], 0, 0),                           # player 4, no style: [dock]
        ])
        # random databases (selectors well and badly formed, profiles from the random generator), files with "database =", menus
        rng = self.rng
        ids = ['NSME', 'NSM?', 'NSMJ', 'nsme', '????', 'N?ME', 'NZLE', 'NSM', 'NSMEE']
        crcs = [bytes.fromhex('0123456789ABCDEF'), bytes.fromhex('FEDCBA9876543210')]
        sels = ['rev=0', 'rev=1', 'rev=0,1', 'rev=2', 'REV=1', 'rev=1,', 'rev=x', 'rev=0001', 'rev = 1', 'rev', 'revision=1', 'rev=-1',
                'crc=' + crcs[0].hex().upper(), 'crc=' + crcs[1].hex(), 'CRC=' + crcs[0].hex(), 'crc=0123', 'crc = ' + crcs[0].hex(), 'crcXYZ', 'crc=' + 'G' * 16]
        for i in range(400):
            lines = []
            for _ in range(rng.randrange(1, 8)):
                r = rng.random()
                if r < .1: lines.append(rng.choice(['# comment', '', 'garbage line', '\ufeffNSME [dock] Z = ZL', 'NSME [dock] Z = ZL\x00']))
                else:
                    q = [rng.choice(ids)] + rng.sample(sels, rng.choice((0, 0, 1, 1, 2)))
                    body = rng.choice(['-', '', ' | '.join(re.split(r'\r\n|\r|\n', self.rnd_profile())[:5]), '[dock] Z = ZL | stick = L stick | start macro = none',
                                       '[pocket] C-Up = Start | start macro = C-Down + C-Up', 'dead zone = 30 | r modifier = half | d-pad = D-pad',
                                       '[dock n64] Z = ZL | L = L | [dock modern] Z = ZL, ZR | C-Up = none | dead zone = 20', 'dock style = n64 | Z = ZL', '[p2] sticks = off | Z = ZL',
                                       '[dock] stick = L stick | [Dock N64] d-pad = D-pad | [dock modern] r modifier = face'])
                    lines.append(' '.join(q) + ('  ' + body if body else '') + rng.choice(['', '  # a game']))
            dbtext = rng.choice(['\n', '\r\n', '\r']).join(lines) + '\n'
            h = H(rng.choice(['NSME', 'NSMJ', 'NZLE', 'nsmE']), rev=rng.choice([0, 1, 2]), crc=rng.choice(crcs + [bytes(8)]))
            dtext = self.rnd_profile() + rng.choice(['', 'database = off\n', 'database = on\n', 'database = on\n', 'database = maybe\n'])
            gtext = self.rnd_profile() + rng.choice(['', '', 'database = off\n', 'database = on\n', '[nowhere]\ndatabase = on\n'])
            texts = (dtext if rng.random() < .8 else None, gtext if rng.random() < .5 else None)
            self.db_case('random %d' % i, dbtext, h, texts, self.random_cases(120), by_hand=False)

    def main(self):
        self.by_hand()
        self.picker()
        self.doc_example()
        self.doc_styles()
        self.no_profile()
        self.random()
        self.database()
        print('padprof_test: %s: %s' % (', '.join('%d %s' % (v, k) for k, v in self.counts.items()), 'FAIL (%d)' % self.fails if self.fails else 'PASS'))
        return 1 if self.fails else 0


if __name__ == '__main__':
    sys.exit(Test().main())
