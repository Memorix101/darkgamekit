"""Reports which DarkBASIC Professional commands DarkGameKit provides.

  python coverage.py                 summary per category
  python coverage.py Sprites Text    also list the missing and stubbed commands of these categories

A command counts as provided when a function of its DarkGDK name (from commands.json) is declared in
DarkGameKit_Lib/*.h; for commands without a DarkGDK wrapper (mostly Core) the name is derived from the
BASIC command (SPRITE EXIST -> dbSpriteExist). The physics commands (category Bullet) have no DarkGDK
names either; DarkGameKit keeps the names of DBPro's DLL functions (ODE_Start, BPhys_RagDollBegin).
Stubs are functions whose body uses DGK_NOT_IMPLEMENTED.
"""
import glob, json, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
lib = os.path.join(here, '..', '..', 'DarkGameKit_Lib')
table = json.load(open(os.path.join(here, 'commands.json')))

headers = ''.join(open(f, encoding='utf-8', errors='replace').read() for f in glob.glob(os.path.join(lib, '*.h')))
sources = ''.join(open(f, encoding='utf-8', errors='replace').read() for f in glob.glob(os.path.join(lib, '*.cpp')))
declared = set(re.findall(r'\b(db\w+\$?|ODE_\w+|BPhys_\w+)\s*\(', headers))
declared_lower = {d.lower().rstrip('$') for d in declared}
stubs = {m.group(1).lower() for m in re.finditer(r'\b(db\w+)\s*\([^)]*\)\s*\{[^{}]*?DGK_NOT_IMPLEMENTED', sources)}

def function_name(row):
    if row['gdk']:
        return re.search(r'(db\w+)\s*\(', row['gdk']).group(1)
    if row['category'] == 'Bullet':
        return row['dll']
    return 'db' + ''.join(w[:1].upper() + w[1:].lower() for w in row['command'].replace('$', '').split())

stats, missing = {}, {}
for row in table:
    if row['keyword']:
        continue
    name = function_name(row)
    s = stats.setdefault(row['category'], [0, 0, 0])
    s[0] += 1
    if name.lower() in stubs:
        s[2] += 1
        missing.setdefault(row['category'], set()).add(name + ' (stub)')
    elif name in declared or name.lower() in declared_lower:
        s[1] += 1
    else:
        missing.setdefault(row['category'], set()).add(name)

total = [0, 0, 0]
print(f"{'category':16} {'overloads':>9} {'provided':>9} {'stubs':>6}")
for cat in sorted(stats):
    s = stats[cat]
    total = [a + b for a, b in zip(total, s)]
    print(f"{cat:16} {s[0]:9} {s[1]:9} {s[2]:6}")
print(f"{'total':16} {total[0]:9} {total[1]:9} {total[2]:6}")
for cat in sys.argv[1:]:
    print(f'\n{cat}:', ', '.join(sorted(missing.get(cat, []))) or 'complete')
