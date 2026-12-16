#!/usr/bin/env python3
"""pkg-config ridotto per ffmpeg.sh: legge solo i .pc in win/terzi/deps/lib/pkgconfig.
Basta per configure di FFmpeg (--version, --exists, --modversion, --cflags, --libs, --static)."""
import os, re, sys

DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'terzi', 'deps', 'lib', 'pkgconfig')


def leggi(nome):
    p = os.path.join(DIR, nome + '.pc')
    if not os.path.exists(p):
        return None
    var = {'pcfiledir': os.path.dirname(p)}
    campi = {}
    for riga in open(p, encoding='utf-8'):
        riga = riga.strip()
        m = re.match(r'^([A-Za-z0-9_.]+)\s*=\s*(.*)$', riga)
        if m:
            var[m.group(1)] = m.group(2)
            continue
        m = re.match(r'^([A-Za-z.]+)\s*:\s*(.*)$', riga)
        if m:
            campi[m.group(1)] = m.group(2)

    def espandi(s):
        for _ in range(10):
            s = re.sub(r'\$\{(\w+)\}', lambda m: var.get(m.group(1), ''), s)
        return s
    for k in list(var):
        var[k] = espandi(var[k])
    return {k: espandi(v) for k, v in campi.items()}


def versione(v):
    return [int(x) for x in re.findall(r'\d+', v)]


def soddisfa(have, op, want):
    a, b = versione(have), versione(want)
    n = max(len(a), len(b))
    a += [0] * (n - len(a)); b += [0] * (n - len(b))
    return {'>=': a >= b, '<=': a <= b, '>': a > b, '<': a < b, '=': a == b, '!=': a != b}[op]


def main(argv):
    opz = [a for a in argv if a.startswith('--')]
    if '--version' in opz:
        print('0.29.2'); return 0
    testo = ' '.join(a for a in argv if not a.startswith('--'))
    richieste = re.findall(r'([A-Za-z0-9_.+-]+)(?:\s*(>=|<=|!=|=|<|>)\s*([0-9.]+))?', testo)
    pcs, uscita = [], []
    for nome, op, ver in richieste:
        pc = leggi(nome)
        if pc is None or (op and not soddisfa(pc.get('Version', '0'), op, ver)):
            if '--print-errors' in opz:
                print(f'Package {nome} {op} {ver} non trovato', file=sys.stderr)
            return 1
        if pc not in pcs:
            pcs.append(pc)
    for pc in pcs:
        if '--modversion' in opz:
            uscita.append(pc.get('Version', ''))
        if '--cflags' in opz:
            uscita.append(pc.get('Cflags', ''))
        if '--libs' in opz:
            uscita.append(pc.get('Libs', ''))
            if '--static' in opz:
                uscita.append(pc.get('Libs.private', ''))
    if uscita:
        print(' '.join(x for x in uscita if x).strip())
    return 0


sys.exit(main(sys.argv[1:]))
