#!/usr/bin/env python3
"""The core's data.json against what the runtime assumes of its slots (lang/mips/include/layout.h), for the controller profiles (n64rt_padfile.c).
    python3 pkg_test.py

The slots are numbered 0, 1, 2 ... with no gap and no two slots' memory overlaps (layout.h). The profiles are opened into slot LAYOUT_GSIO_SLOT, the GameShark
file's, and read to LAYOUT_GSIO: the slot must have no file of its own (no "filename", not required: nothing is loaded into it when the core starts), must not be
written back when the core quits (no "nonvolatile": true -- the Pocket's write-back of a slot), must be at LAYOUT_GSIO, and its size_maximum must hold any file
the runtime reads (PADPROF_FILE_MAX: n64rt_padprof.h), and so must the buffer (LAYOUT_GSIO_MAX)."""
import json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
CORE = os.path.join(ROOT, 'pkg', 'pocket', 'Cores', 'tortuga.Mirlo64')
fails = []


def check(cond, what):
    if not cond: fails.append(what)


def defines(path, prefix):
    d = {}
    for line in open(path):
        m = re.match(r'#define\s+(%s\w*)\s+(0x[0-9A-Fa-f]+|\d+)u?\b' % prefix, line)
        if m: d[m.group(1)] = int(m.group(2), 0)
    return d


def main():
    ds = json.load(open(os.path.join(CORE, 'data.json')))['data']['data_slots']
    L = defines(os.path.join(ROOT, 'lang', 'mips', 'include', 'layout.h'), 'LAYOUT_')
    P = defines(os.path.join(ROOT, 'lang', 'n64rt', 'n64rt_padprof.h'), 'PADPROF_')
    check(sorted(s['id'] for s in ds) == list(range(len(ds))), 'data.json: the slots are not numbered 0, 1, 2 ... with no gap')
    spans = sorted((int(s['address'], 16), int(s['address'], 16) + int(s['size_maximum'], 16), s['name']) for s in ds if 'size_maximum' in s)
    for (a0, e0, n0), (a1, e1, n1) in zip(spans, spans[1:]):
        check(e0 <= a1, 'data.json: "%s" and "%s" overlap' % (n0, n1))
    slot = {s['id']: s for s in ds}
    n = L['LAYOUT_GSIO_SLOT']
    io = slot.get(n, {})
    bridge = lambda cpu: cpu - 0x3C000000                  # (the CPU's 0x4000_0000 is the bridge's 0x0400_0000: layout.h)
    check(int(io.get('address', '0'), 16) == bridge(L['LAYOUT_GSIO']), 'data.json: slot %d is not at LAYOUT_GSIO' % n)
    check('filename' not in io and not io.get('required'), 'data.json: slot %d has a file of its own, or is required' % n)
    check(not io.get('nonvolatile'), 'data.json: slot %d is nonvolatile (written back when the core quits)' % n)
    fmax = P['PADPROF_FILE_MAX']
    check(fmax <= int(io.get('size_maximum', '0'), 16), 'PADPROF_FILE_MAX is more than slot %d\'s size_maximum' % n)
    check(fmax <= L['LAYOUT_GSIO_MAX'], 'PADPROF_FILE_MAX is more than LAYOUT_GSIO_MAX')
    for f in fails: print('FAIL', f)
    print('pkg_test: data.json %d slots, slot %d for the controller profiles: %s' % (len(ds), n, 'FAIL' if fails else 'PASS'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
