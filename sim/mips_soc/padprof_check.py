#!/usr/bin/env python3
"""padprof_check.py <tb_soc> <runtime n64rt.bin> <padprof_rom.z64> <out dir>: the controller profiles (lang/n64rt/n64rt_padfile.c, n64rt_padprof.h) on the
whole SoC. The bench is the Pocket: POCKET_FS the card (the profiles), PAD .. PAD4 the controllers, INTERACT the core's menu. The game is padprof_rom
(lang/n64rt/test/padprof_rom.mk), which logs each new answer of the four controllers to the PIF; the log is checked against what padprof_host (the host
build of n64rt_padprof.h and n64rt_pad.h, which padprof_test.py checks against the documentation) says the same keys, sticks and settings give.

  run N  no file on the card: the log is what the menu's settings alone give (v1.0.2); the Pocket is asked for two files and the ROM's path, nothing else
  run P  /Assets/n64/common/default.pad and /Saves/n64/common/padprof_rom.pad: the Pocket's controller and three Dock pads (one with stick bytes on
         type 2), with sections [all], [pocket], [dock] and [p2]; the game's file over default.pad's, also where default.pad's section is more specific
  run M  a default.pad of 72 KiB (more than 16 KiB: not used, and no "too large" error of the Pocket's framework: slot 10 takes 4 MiB) and the game's file
  run E  no POCKET_FS: the bench's empty card (tb_soc) answers "not there" at once, so a bench with no card does not wait (a short run, no controllers)
  run Q  no POCKET_FS and POCKET_SILENT: a Pocket that never answers -- one command, its 0.5 s, no other; no profile; the game starts (no controllers)
  run R  run P's files and "Restart Game" (INTERACT_AT) at field 25: both files are read again at the restart, and the game starts again (no controllers)
  run S  the Dock styles: four Dock pads (types 3, 3, 2, 3), players 1 and 3 n64 by default.pad's [p1] and [p3], player 3 modern again by the game's [p3],
         player 2 no style, player 4's sticks off (a USB pad's stick bytes, not read), player 3's type 2 pad sending no stick bytes for a while;
         [dock], [dock n64], [dock modern] and [dock no sticks] each giving what it should to whom, and a C button on a stick only given a key without sticks;
         the game's file says "database = on", and the database's line for the ROM has a [dock n64] part and a [dock modern] part, each under the files
         for the players of that style
  run D  default.pad with "database = on", the game's file, and the database /Assets/n64/common/n64paddb.txt: a line for the ROM that is not understood
         ("crc = ..." with spaces: passed over), then its line (by its CRCs), which fills in only what the files and the menu leave
  (N, P and M have an n64paddb.txt on the card too, and no "database = on": it is not opened)
  run W  swap sticks: default.pad's [p2] "swap sticks = on" under a [dock] of L stick and C buttons on the R stick; players 1 and 2 push each stick
BASE=<v1.0.2's n64rt.bin>: also v1.0.2 with and without POCKET_FS (short runs), for the time the start takes: the boot's last line (the bench's UTRACE: the
cycle of each byte the program prints) and the game's age (the CPU's Count when padprof_rom starts) of each runtime are printed and compared.

RUNS=S,N (say): those runs only, and the checks that need no other. NOSIM=1: the checks only, on the runs an earlier call left in <out dir>. Slow: N, P,
M and S are some 60 to 80 Mcycles of the SoC each; all run in parallel."""
import os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
R = os.path.abspath(os.path.join(HERE, '..', '..'))
TB, RT, ROM, OUT = (os.path.abspath(a) for a in sys.argv[1:5])
BASE = os.path.abspath(os.environ['BASE']) if os.environ.get('BASE') else None
os.makedirs(OUT, exist_ok=True)
HOST = os.path.join(OUT, 'padprof_host')
subprocess.check_call(['gcc', '-O1', '-Wall', '-Wextra', '-Werror', '-o', HOST, os.path.join(R, 'lang', 'n64rt', 'test', 'padprof_host.c')])
SLOT = 10                                             # (layout.h: LAYOUT_GSIO_SLOT)

# the menu: Stick L stick, Start macro C-Down + C-Up, R as modifier Face C buttons, Stick dead zone 10 %, C buttons R stick
MENU = {0x1000012C: 1, 0x10000120: 14, 0x10000110: 1, 0x10000124: 3, 0x10000128: 1}

def menu_words():
    """the two words the runtime reads (INTERACT0, INTERACT1) after the menu's writes: mirlo_regs.sv's fields"""
    src = open(os.path.join(R, 'rtl', 'soc', 'mirlo_regs.sv')).read()
    w = [0, 0]
    for a, v in MENU.items():
        n = (a - 0x10000100) // 4
        m = re.search(r"5'd%d:\s*ia([01])\[(\d+)(?::(\d+))?\]\s*<=" % n, src)
        word, hi, lo = int(m.group(1)), int(m.group(2)), int(m.group(3) or m.group(2))
        w[word] |= (v & ((1 << (hi - lo + 1)) - 1)) << lo
    return w

DEFAULT_PAD = '''# every game: the Dock's pads with Z on ZL and L on L, their D-pad the N64's, no Start macro; player 2's Pocket keys: no Z
[dock]
Z = ZL
L = L
d-pad = D-pad
start macro = none
[p2]
Z = none
'''
GAME_PAD = '''\ufeff# this game: the handheld's C-Up on Select, C-Down on ZR; player 2's stick is the R stick; the Dock's Start macro back; Z on L for everyone
[pocket]\r
C-Up = Select\r
C-Down = ZR\r
[dock]
start macro = C-Left + C-Right
[p2]
stick = R stick
[all]
Z = L
nonsense line
'''
BIG_PAD = '# a file of more than 16 KiB: not used\n' + '#' * 72000 + '\n[all]\nA = B\n'
# the controllers: (player, keys, stick word) a state each, with every controller at rest between two
T1, T2, T3 = 1 << 28, 2 << 28, 3 << 28
KEY = dict(up=0, down=1, left=2, right=3, A=4, B=5, X=6, Y=7, L1=8, R1=9, L2=10, R2=11, select=14, start=15)
def k(*names): return sum(1 << KEY[n] for n in names)
def joy(lx, ly, rx, ry): return lx | ly << 8 | rx << 16 | ry << 24
C = joy(0x80, 0x80, 0x80, 0x80)
STATES = [  # one controller pressed at a time
    (0, T1 | k('select'), 0), (0, T1 | k('R2'), 0), (0, T1 | k('L1'), 0), (0, T1 | k('L2'), 0), (0, T1 | k('select', 'R2'), 0),
    (0, T1 | k('R1', 'X'), 0), (0, T1 | k('up', 'A'), 0), (0, T1 | k('start'), 0),
    (1, T3 | k('L2'), C), (1, T3 | k('L1'), C), (1, T3 | k('up'), C), (1, T3 | k('X', 'Y'), C), (1, T3 | k('start'), C),
    (1, T3, joy(0x80, 0x80, 0xFF, 0x60)), (1, T3, joy(0x20, 0xE0, 0x80, 0x80)),
    (2, T2 | k('L2'), C), (2, T2, joy(0xC0, 0x40, 0x80, 0x80)), (2, T2 | k('left'), 0), (2, T2 | k('up'), C),
    (3, T3 | k('R1', 'A'), joy(0x80, 0x10, 0x80, 0x80)), (3, T3 | k('select', 'R2'), C),
]
# run D: the game's file says less (its [pocket] C-Down only); the database's line for this ROM (no ID: by its CRCs, 0) gives the Dock's C-Up, player 3's
# stick (the menu's Stick is changed: not used), a dead zone of 30 % (the menu's is at its default: used) and the Pocket's C-Down (the game file's wins)
DEFAULT_PAD_D = DEFAULT_PAD + 'database = on\n'
GAME_PAD_D = '[pocket] C-Down = ZR\n'
PADDB = '''# the test's database
NSME  [pocket] A = B                                   # another game
???? crc = 0000000000000000  [pocket] A = B | [dock] Z = R    # not understood: passed over
???? crc=0000000000000000  [dock] C-Up = Select | dead zone = 30 | [p3] stick = R stick | [pocket] C-Down = ZL   # this ROM
'''
# run S: every pad in the Dock, player 3's without analog; player 1 an 8BitDo 64 (n64), 2 no style ([dock] alone), 3 n64 in default.pad but modern for this
# game, 4 a pad on USB whose sticks are off (its X byte at rest 0x03, as the Dock sends it: not read): C-Down, on the right stick only, then on Select
STYLE_DEFAULT = '''[p1]
dock style = n64
[p3]
dock style = n64
[p4]
sticks = off
[dock]
stick = L stick
c buttons = R stick
C-Down = none
[dock n64]
Z = ZL
L = L
d-pad = D-pad
[dock modern]
Z = ZL, ZR
C-Up = none
[dock no sticks]
Z = ZL, R
[pocket]
dock style = modern
'''
STYLE_GAME = '''[p3]
dock style = modern
[dock n64]
start macro = none
database = on
'''
# run S's database: a "dock style" line for the ROM (not understood: the style is the player's), then its line: n64 pads get ZR as C-Left too, modern ones a
# dead zone of 30 % (the menu's is at its default) and not Z on A (the files give Z)
PADDB_S = '''???? crc=0000000000000000  dock style = n64 | [dock n64] C-Left = ZR
???? crc=0000000000000000  [dock n64] C-Left = ZR, Y | [dock modern] Z = A | dead zone = 30 |[dock n64] dead zone = 10
'''
STATES_S = [
    (0, T3 | k('L2'), C), (0, T3 | k('L1'), C), (0, T3 | k('up'), C), (0, T3 | k('R2'), C), (0, T3 | k('select', 'R2'), C), (0, T3, joy(0x80, 0x80, 0x80, 0x00)),
    (1, T3 | k('L2'), C), (1, T3 | k('R2'), C), (1, T3 | k('up'), C), (1, T3 | k('select', 'R2'), C), (1, T3, joy(0xA8, 0x80, 0x80, 0x80)),
    (1, T3 | k('select'), C), (1, T3, joy(0x80, 0x80, 0x80, 0xFF)),
    (2, T2 | k('R2'), C), (2, T2 | k('L1'), C), (2, T2 | k('left'), 0), (2, T2 | k('select'), 0), (2, T2 | k('R2'), 0), (2, T2 | k('select'), C),
    (3, T3 | k('R2'), joy(0x03, 0x80, 0x03, 0x80)), (3, T3 | k('L1'), joy(0x03, 0x80, 0x03, 0x80)), (3, T3, joy(0x03, 0x80, 0xFF, 0x80)),
    (3, T3 | k('left'), joy(0x03, 0x80, 0x03, 0x80)), (3, T3, joy(0xC3, 0x10, 0x03, 0x80)), (3, T3 | k('select'), joy(0x03, 0x80, 0x03, 0x80)),
    (3, T3 | k('R1'), joy(0x03, 0x80, 0x03, 0x80)),
]
REST_S = {0: T3, 1: T3, 2: T2, 3: T3}
# run W: player 2 an Xbox controller (its sticks swapped back), player 1 not
SWAP_DEFAULT = '[p2]\nswap sticks = on\n[dock]\nstick = L stick\nc buttons = R stick\n'
STATES_W = [(1, T3, joy(0x00, 0x80, 0x80, 0x80)), (1, T3, joy(0x80, 0x80, 0x00, 0x80)), (0, T3, joy(0x00, 0x80, 0x80, 0x80)), (0, T3, joy(0x80, 0x80, 0x00, 0x80))]
REST_W = {0: T3, 1: T3, 2: T3, 3: T3}
REST_JOY_S = {0: C, 1: C, 2: C, 3: joy(0x03, 0x80, 0x03, 0x80)}
FIRST, HOLD, GAP = 30, 1, 1               # (the game polls well before field 30: the states from 30, each held a field (some 8 reads), one at rest after)
REST = {0: T1, 1: T3, 2: T2, 3: T3}       # (a pad at rest: its type, no key, the sticks centred -- the Pocket's controller has no stick bytes)
REST_JOY = {0: 0, 1: C, 2: C, 3: C}
DUMP_WORDS = 1024                          # (padprof_rom's log, and its word 1020: the Count at the game's start)

def pad_env(states=STATES, rest=REST, rest_joy=REST_JOY):
    env = {}
    segs = {p: [] for p in range(4)}
    f = 0
    REST, REST_JOY = rest, rest_joy
    for i, (pl, keys, j) in enumerate(states):
        a = FIRST + i * (HOLD + GAP)
        for p in range(4):
            if p == pl: segs[p].append('%d-%d:%x/%x' % (a, a + HOLD - 1, keys, j))
            else: segs[p].append('%d-%d:%x/%x' % (a, a + HOLD - 1, REST[p], REST_JOY[p]))
            segs[p].append('%d-%d:%x/%x' % (a + HOLD, a + HOLD + GAP - 1, REST[p], REST_JOY[p]))
        f = a + HOLD + GAP
    for p in range(4):
        segs[p].insert(0, '0-%d:%x/%x' % (FIRST - 1, REST[p], REST_JOY[p]))
        segs[p].append('%d-%d:%x/%x' % (f, f + 1000, REST[p], REST_JOY[p]))      # (the pads stay, at rest, to the run's end: a pad the script leaves is unplugged)
        env['PAD' if p == 0 else 'PAD%d' % (p + 1)] = ','.join(segs[p])
    return env, f

def host(profiles, cases, s0, s1):
    out = subprocess.run([HOST] + list(profiles), input=''.join('%x %x %x %x %x\n' % (p, kk, j, s0, s1) for p, kk, j in cases),
                         capture_output=True, text=True, check=True).stdout.split()
    return [int(out[3 * i], 16) << 16 | (int(out[3 * i + 1]) & 255) << 8 | (int(out[3 * i + 2]) & 255) for i in range(len(cases))]

def expected(profiles, s0, s1, states=STATES, rest_k=REST, rest_joy=REST_JOY):
    """the four controllers' words in each state and at rest, deduplicated as the game logs them"""
    seq = []
    rest = host(profiles, [(p, rest_k[p], rest_joy[p]) for p in range(4)], s0, s1)
    seq.append(tuple(rest))
    for pl, keys, j in states:
        st = list(rest)
        st[pl] = host(profiles, [(pl, keys, j)], s0, s1)[0]
        for s in (tuple(st), tuple(rest)):
            if seq[-1] != s: seq.append(s)
    return seq

UBYTE = re.compile(r'^.?\[u (\d+) pc [0-9a-f]+ xreq \d xaddr [0-9a-f]+ byte ([0-9a-f]{2})\]$', re.M)    # (UTRACE; after the byte itself, which the bench echoes)

def printed(text):
    """what the program printed, from the bench's UTRACE lines (with UTRACE the log has it one byte a line)"""
    return ''.join(chr(int(m.group(2), 16)) for m in UBYTE.finditer(text))

def boot_line(text):
    """the cycle of the last byte of the boot's last line ("osTvType"), from the bench's UTRACE lines"""
    out = ''
    for m in UBYTE.finditer(text):
        out += chr(int(m.group(2), 16))
        if out.endswith('\n') and 'osTvType' in out[out.rfind('\n', 0, len(out) - 1) + 1:]: return int(m.group(1))
    return None

def run(name, rt, files, fs=True, pads=True, mcyc=None, extra=None, styles=False, states=None, db=PADDB):
    d = os.path.join(OUT, name)
    nosim = os.environ.get('NOSIM') and os.path.exists(os.path.join(d, 'run.log'))     # (NOSIM=1: the checks again, on the runs an earlier call left)
    if not nosim: shutil.rmtree(d, ignore_errors=True)
    pfs = os.path.join(d, 'pfs')
    os.makedirs(os.path.join(pfs, 'Assets', 'n64', 'common'), exist_ok=True); os.makedirs(os.path.join(pfs, 'Saves', 'n64', 'common'), exist_ok=True)
    shutil.copy(ROM, os.path.join(pfs, 'Assets', 'n64', 'common', 'padprof_rom.z64'))
    prof = {}
    for rel, text in files + [('Assets/n64/common/n64paddb.txt', db)]:
        f = os.path.join(pfs, rel)
        open(f, 'w', newline='').write(text)
        prof['default' if rel.endswith('default.pad') else 'db' if rel.endswith('n64paddb.txt') else 'game'] = f
    prof_args = (['-G', prof['game']] if 'game' in prof else []) + ['-B', prof['db'], '-H', open(ROM, 'rb').read(0x40).hex()] + \
                ([prof['default']] if 'default' in prof else [])
    pads_of = states or ((STATES_S, REST_S, REST_JOY_S) if styles else (STATES, REST, REST_JOY))
    pe, last = pad_env(*pads_of)
    env = dict(os.environ, ROM=ROM, INTERACT=','.join('0x%08X:%d' % kv for kv in MENU.items()), DUMP='0x43B00000,%d' % DUMP_WORDS, UTRACE='4000')
    env.pop('POCKET_FS', None); env.pop('BASE', None)
    if fs: env['POCKET_FS'] = pfs
    if pads: env.update(pe)
    env.update(extra or {})
    cyc = mcyc or (last + 6) * 1042 // 1000 + 4          # (a field is 1.04 Mcycles of the SoC)
    if not nosim:
        with open(os.path.join(d, 'run.log'), 'w') as log:
            subprocess.run([TB, rt, '-c', str(cyc)], env=env, stdout=log, stderr=subprocess.STDOUT, cwd=d)
    text = open(os.path.join(d, 'run.log')).read()
    words = {int(a, 16): int(v, 16) for a, v in re.findall(r'^([0-9a-f]{8}): ([0-9a-f]{8})$', text, re.M)}
    n = words.get(0x43B00000, 0)
    logged = [tuple(words[0x43B00004 + 16 * i + 4 * c] for c in range(4)) for i in range(n)]
    s0, s1 = menu_words()
    want = expected(prof_args, s0, s1, *pads_of) if pads else None
    out = printed(text)
    r = dict(name=name, text=text, logged=logged, want=want, ok=logged == want if pads else n > 0,
             cmds=re.findall(r'\[pocket: (OPENFILE slot \d+ \S+ flags \d+ -> -?\d+|GETFILE slot \d+ -> [^\]\s]*|READ slot \d+ \S+: \d+ bytes)', text),
             used=re.findall(r'n64rt: controller profile (\S+): (\d+) bytes, (\d+) lines used, (\d+) not understood', out),
             db=re.findall(r'n64rt: controller database \S+: \d+ bytes, line (\d+) for .{4}: (\d+) used, (\d+) lines for it not understood', out),
             styles=re.findall(r'n64rt: controller profiles: Dock style p1 ([^,\n]+), p2 ([^,\n]+), p3 ([^,\n]+), p4 ([^,\n]+)\n', out),
             big=re.findall(r'n64rt: controller profile (\S+): (\d+) bytes, more than 16384: not used', out),
             err='[pocket: ERROR' in text, boot=boot_line(text), count=words.get(0x43B00000 + 4 * 1020))
    print('run %s: %d states logged%s: %s; commands %s; read %s; boot %s cycles, Count at the game\'s start %s' % (
        name, len(logged), ', %d expected' % len(want) if pads else '', 'PASS' if r['ok'] else 'FAIL', r['cmds'], r['used'] + r['big'], r['boot'], r['count']))
    if pads and not r['ok']:
        for i in range(max(len(logged), len(want))):
            a = logged[i] if i < len(logged) else None; b = want[i] if i < len(want) else None
            if a != b: print('   %3d: logged %s  expected %s' % (i, a and ' '.join('%08x' % x for x in a), b and ' '.join('%08x' % x for x in b)))
    return r

jobs = {
    'N': (RT, []),
    'P': (RT, [('Assets/n64/common/default.pad', DEFAULT_PAD), ('Saves/n64/common/padprof_rom.pad', GAME_PAD)]),
    'M': (RT, [('Assets/n64/common/default.pad', BIG_PAD), ('Saves/n64/common/padprof_rom.pad', GAME_PAD)]),
    'E': (RT, [], dict(fs=False, pads=False, mcyc=25)),
    'Q': (RT, [], dict(fs=False, pads=False, mcyc=60, extra=dict(POCKET_SILENT='1'))),     # (v1.0.2 is in the game by some 20 Mcycles; no answer adds 0.5 s, 31 Mcycles)
    'R': (RT, [('Assets/n64/common/default.pad', DEFAULT_PAD), ('Saves/n64/common/padprof_rom.pad', GAME_PAD)],
          dict(pads=False, mcyc=60, extra=dict(INTERACT_AT='25:0x10000130:1'))),     # (the game is in by field 21; the restarted one by some 20 fields later)
    'D': (RT, [('Assets/n64/common/default.pad', DEFAULT_PAD_D), ('Saves/n64/common/padprof_rom.pad', GAME_PAD_D)]),
    'S': (RT, [('Assets/n64/common/default.pad', STYLE_DEFAULT), ('Saves/n64/common/padprof_rom.pad', STYLE_GAME)], dict(styles=True, db=PADDB_S)),
    'W': (RT, [('Assets/n64/common/default.pad', SWAP_DEFAULT)], dict(states=(STATES_W, REST_W, {p: C for p in range(4)}))),
}
if BASE:
    jobs['BN'] = (BASE, [], dict(pads=False, mcyc=25))
    jobs['BQ'] = (BASE, [], dict(fs=False, pads=False, mcyc=25))
if os.environ.get('RUNS'): jobs = {n: j for n, j in jobs.items() if n in os.environ['RUNS'].split(',')}
with ThreadPoolExecutor(len(jobs)) as ex:
    fut = {n: ex.submit(run, n, j[0], j[1], **(j[2] if len(j) > 2 else {})) for n, j in jobs.items()}
    res = {n: f.result() for n, f in fut.items()}
op = lambda r: [c for c in r['cmds'] if not c.startswith('READ')]
NONE3 = ['OPENFILE slot %d /Assets/n64/common/default.pad flags 0 -> 3' % SLOT, 'GETFILE slot 0 -> /Assets/n64/common/padprof_rom.z64',
         'OPENFILE slot %d /Saves/n64/common/padprof_rom.pad flags 0 -> 3' % SLOT]
checks = [   # (what, the runs it needs, the check)
    ('N: two opens in slot 10, not there (3), the ROM\'s path between them; nothing read', 'N',
     lambda N: op(N) == NONE3 and not N['used'] and not N['err']),
    ('P: both files read, the game\'s after default.pad\'s, one line not understood', 'P', lambda P: [u[0] for u in P['used']] == [
        '/Assets/n64/common/default.pad', '/Saves/n64/common/padprof_rom.pad'] and P['used'][1][3] == '1' and not P['err']),
    ('M: default.pad of 72 KiB opened but not read or used, no framework error; the game\'s file read', 'M',
     lambda M: [b[0] for b in M['big']] == ['/Assets/n64/common/default.pad'] and [u[0] for u in M['used']] == ['/Saves/n64/common/padprof_rom.pad']
     and not M['err'] and not any('default.pad' in c for c in M['cmds'] if c.startswith('READ'))),
    ('E: no card: the same three commands, answered at once (the empty card); no profile; the game starts', 'EN', lambda E, N: op(E) == NONE3 and E['ok']
     and not E['used'] and E['boot'] is not None and N['boot'] is not None and abs(E['boot'] - N['boot']) < 100000),
    ('Q: no Pocket: no profile, the game starts', 'Q', lambda Q: Q['ok'] and not Q['used']),
    ('R: Restart Game: both files read at the start and again at the restart, and the game started again', 'R',
     lambda R_: [u[0] for u in R_['used']] == ['/Assets/n64/common/default.pad', '/Saves/n64/common/padprof_rom.pad'] * 2 and R_['ok'] and not R_['err']
     and printed(R_['text']).count('osTvType') == 2),
    ('S: Dock styles: both files read, every line understood but default.pad\'s [pocket] "dock style"; p1 n64, p2 none, p3 modern (the game\'s [p3] over default.pad\'s), p4\'s sticks off',
     'S', lambda S: [(u[0], u[3]) for u in S['used']] == [('/Assets/n64/common/default.pad', '1'), ('/Saves/n64/common/padprof_rom.pad', '0')]
     and S['styles'] == [('n64', 'none', 'modern', 'none (sticks off)')] and not S['err']),
    ('N, P, M: no "database = on": the database not opened', 'NPM', lambda N, P, M: not any('n64paddb' in c for r in (N, P, M) for c in r['cmds'])),
    ('D: the database read, line 4 found (its 4 statements used), one line for the ROM passed over', 'D',
     lambda D: [c.split(' -> ')[1] for c in op(D) if c.startswith('OPENFILE')] == ['0', '0', '0'] and D['db'] == [('4', '4', '1')] and not D['err']),
    ('S: the database\'s line 2 used (its 4 statements), line 1 ("dock style" in it) passed over', 'S', lambda S: S['db'] == [('2', '4', '1')]),
    ('N, P, M, D: the controllers as padprof_host says', 'NPMD', lambda N, P, M, D: N['ok'] and P['ok'] and M['ok'] and D['ok']),
    ('S: the four Dock pads (types 3, 3, 2, 3) as padprof_host says', 'S', lambda S: S['ok']),
    ('W: swap sticks: default.pad read, every line understood; p2\'s sticks swapped; the controllers as padprof_host says', 'W',
     lambda W: [(u[0], u[3]) for u in W['used']] == [('/Assets/n64/common/default.pad', '0')] and W['styles'] == [('none', 'none (sticks swapped)', 'none', 'none')]
     and W['ok'] and not W['err']),
]
if BASE and 'BN' in res and 'BQ' in res:
    BN, BQ = res['BN'], res['BQ']
    for a, b_, what in (('N', BN, 'with a Pocket that answers (no file)'), ('E', BQ, 'with the bench\'s empty card'), ('Q', BQ, 'with no Pocket')):
        a = res.get(a)
        if a and a['boot'] and b_['boot']:
            print('the start %s: %d cycles more than v1.0.2 to the boot\'s last line; the game\'s Count at its start %+d against v1.0.2\'s' % (
                what, a['boot'] - b_['boot'], (a['count'] or 0) - (b_['count'] or 0)))
    checks.append(('v1.0.2: the runs started the game', ['BN', 'BQ'], lambda BN, BQ: BN['ok'] and BQ['ok']))
done = []
for what, needs, fn in checks:
    if all(n in res for n in needs):
        good = bool(fn(*(res[n] for n in needs)))
        done.append(good)
        print('%s %s' % ('PASS' if good else 'FAIL', what))
sys.exit(0 if done and all(done) else 1)
