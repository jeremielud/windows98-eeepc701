# texts.py texts.txt out.h: the texts as C arrays in Windows-1252
import sys
names, columns = [], [[] for _ in range(5)]
for number, line in enumerate(open(sys.argv[1], encoding='utf-8').read().split('\n'), 1):
    if not line or line[0] == '#': continue
    parts = line.split('|')
    if len(parts) != 6: sys.exit(f'{sys.argv[1]}:{number}: {len(parts) - 1} languages')
    names.append(parts[0])
    for column, text in zip(columns, parts[1:]): column.append(text.replace('\\n', '\r\n').encode('cp1252'))
c = lambda b: '"' + ''.join(chr(x) if 32 <= x < 127 and x not in b'"\\?' else f'\\{x:03o}' for x in b) + '"'
out = '// made by texts.py from texts.txt\nenum { ' + ', '.join('T' + n for n in names) + ', Texts };\nstatic const char *const texts[5][Texts] = {\n'
open(sys.argv[2], 'w').write(out + ''.join('{' + ',\n'.join(map(c, column)) + '},\n' for column in columns) + '};\n')
