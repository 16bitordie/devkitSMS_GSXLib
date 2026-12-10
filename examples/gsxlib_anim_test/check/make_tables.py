"""Writes ../tables.c: the test ROM's animation tables, from tables.TABLES.

    python make_tables.py
"""
import os

from tables import TABLES

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    out = ['/* The test ROM\'s animation tables: written by check/make_tables.py',
           '   from check/tables.py - change them there. */', '',
           '#include "tables.h"', '']
    for i, t in enumerate(TABLES):
        out.append('/* %d: %s */' % (i, t['name']))
        out.append('static const unsigned char t%d[%d] = {' % (i, len(t['blob'])))
        b = t['blob']
        for at in range(0, len(b), 16):
            out.append('  ' + ','.join('0x%02X' % v for v in b[at:at + 16]) + ',')
        out.append('};')
        out.append('')
    out.append('const unsigned char *const tables[TABLES] = {')
    out.append('  ' + ', '.join('t%d' % i for i in range(len(TABLES))))
    out.append('};')
    out.append('const unsigned int firstTiles[TABLES] = {')
    out.append('  ' + ', '.join(str(t['first']) for t in TABLES))
    out.append('};')
    with open(os.path.join(HERE, '..', 'tables.c'), 'w', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    with open(os.path.join(HERE, '..', 'tables.h'), 'w', newline='\n') as f:
        f.write('/* written by check/make_tables.py */\n'
                '#define TABLES %d\n'
                'extern const unsigned char *const tables[TABLES];\n'
                'extern const unsigned int firstTiles[TABLES];\n' % len(TABLES))
    print('%d tables, %d bytes' % (len(TABLES), sum(len(t['blob']) for t in TABLES)))


if __name__ == '__main__':
    main()
