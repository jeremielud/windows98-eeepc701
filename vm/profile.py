#!/usr/bin/env python3
# profile.py SECONDS [SOCKET], with EXTRA='-qmp unix:vm/profile.sock,server,nowait' for stick.sh: where the processor of the virtual machine is, sampled through QEMU; halted samples are left out.
# Names come from build/netbsd-win98 (kernel) and build/neo98-console.g (the program); the rest is Windows' own code.
import bisect, collections, json, re, socket, subprocess, sys, time
from pathlib import Path
B = Path(__file__).resolve().parent.parent / 'build'
def table(file):
    rows = sorted((int(a, 16), n) for a, t, n in (l.split(None, 2) for l in subprocess.run(['nm', '-C', str(file)], capture_output=True, text=True).stdout.splitlines() if len(l.split(None, 2)) == 3) if t in 'tTwW')
    return [r[0] for r in rows], [r[1].strip() for r in rows]
kernel, program = table(B / 'netbsd-win98'), table(B / 'neo98-console.g')
# LIBRARIES="BASE=FILE …": the shared libraries of the program, with the address of their first byte
import os
libraries = []
for word in os.environ.get('LIBRARIES', '').split():
    base, file = word.split('='); base = int(base, 16); a, n = table(file)
    if not a:
        rows = sorted((int(l.split()[1], 16), l.split()[7].split('@')[0]) for l in subprocess.run(['readelf', '-W', '--dyn-syms', file], capture_output=True, text=True).stdout.splitlines() if ' FUNC ' in l and int(l.split()[1], 16))
        a, n = [r[0] for r in rows], [r[1] for r in rows]
    libraries.append((base, (a, n), Path(file).name))
def library(a):
    for base, t, file in sorted(libraries, reverse=True, key=lambda l: l[0]):
        if a >= base: return f'{file} {name(t, a - base)}'
    return f'{a >> 12:05x}'
def name(t, a): i = bisect.bisect(t[0], a) - 1; return t[1][i] if i >= 0 else '?'
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[2] if len(sys.argv) > 2 else str(B.parent / 'vm/profile.sock')); f = s.makefile('rw')
def ask(**c):
    f.write(json.dumps(c) + '\n'); f.flush()
    while True:
        r = json.loads(f.readline())
        if 'return' in r or 'error' in r: return r.get('return')
f.readline(); ask(execute='qmp_capabilities')
samples, total, halted = collections.Counter(), 0, 0; kinds = collections.Counter(); end = time.time() + float(sys.argv[1])
while time.time() < end:
    r = ask(execute='human-monitor-command', arguments={'command-line': 'info registers'}); total += 1
    ip = int(re.search(r'EIP=(\w+)', r)[1], 16); halt = re.search(r'HLT=(\d)', r)[1] == '1'; base = int(re.search(r'CS =\w+ (\w+)', r)[1], 16)
    if halt: halted += 1; continue
    a = (ip + base) & 0xffffffff
    if a >= 0xc0000000:
        n = name(kernel, a)
        if n in ('x86_stihlt', 'x86_mwait', 'acpicpu_cstate_idle', 'idle_loop'): halted += 1; continue
        k = 'kernel'
    elif base == 0 and 0x70000000 <= a < 0x72000000: n, k = name(program, a), 'neo98'
    elif base == 0: n, k = library(a), 'library'
    else: n, k = f'windows {a - base & 0xffff0000:08x}' if base else '?', 'windows'
    if k == 'library':   # who called it: the first address of the program on the stack
        words = re.findall(r'0x(\w{8})', re.sub(r'(?m)^\w+:', '', ask(execute='human-monitor-command', arguments={'command-line': 'x/24xw $esp'})))
        n += ' <- ' + next((name(program, int(w, 16)) for w in words if 0x70000000 <= int(w, 16) < 0x72000000), '?')[:90]
    kinds[k] += 1; samples[k + ' ' + n[:150]] += 1
busy = total - halted; print(f'{total} samples, {busy} busy', dict(kinds))
for n, c in samples.most_common(45): print(f'{100 * c / max(busy, 1):5.1f} % {n}')
