"""Builds commands.json: every DarkBASIC Professional command joined with its DarkGDK C++ function.

Source: the MIT-licensed DarkBASIC Professional sources,
https://github.com/Dark-Basic-Software-Limited/Dark-Basic-Pro (Copyright (c) 1999-2015 The Game Creators Ltd)

  git clone --depth 1 https://github.com/Dark-Basic-Software-Limited/Dark-Basic-Pro dbpro
  python extract.py dbpro

BASIC commands come from the string tables in DarkSDK/*/*.rc ("NAME[%types%symbol%params";
"[" marks a function, the first type is its return type). Types: L integer, F float, S string,
D dword, O double float, R double integer, B byte, W word, Y unsigned byte, X any, * output
variable, H array. C++ signatures come from the DARKSDK_COMPILE wrappers in Shared/*/*.cpp.
"dll" is the undecorated name of the DLL function behind the command (?ODE_Start@@YAXXZ -> ODE_Start).
"""
import collections, glob, json, os, re, sys

def read_rc(sdk):
    rows = []
    for rc in sorted(glob.glob(os.path.join(sdk, 'DarkSDK', '*', '*.[rR][cC]'))):
        cat = os.path.basename(os.path.dirname(rc))
        for m in re.finditer(r'IDS_\w+\s+"([^"]*)"', open(rc, encoding='latin-1').read()):
            parts = m.group(1).split('%')
            if len(parts) < 3:
                continue
            name, types, sym = parts[0], parts[1], parts[2]
            func = name.endswith('[')
            ret = types[:1] if func else ''
            args = types[1:] if func else types
            rows.append(dict(category=cat, command=name.rstrip('['), returns=ret,
                             args='' if args == '0' else args, params=parts[3] if len(parts) > 3 else '', sym=sym))
    seen, out = set(), []
    for r in rows:
        k = (r['category'], r['command'], r['returns'], r['args'])
        if k not in seen:
            seen.add(k)
            out.append(r)
    return out

SIG = re.compile(r'^[ \t]*((?:const\s+)?(?:unsigned\s+)?[A-Za-z_]\w*\s*\**)\s+(\**)\s*(db[A-Z0-9]\w*)\s*\(([^;{)]*)\)\s*(\{|$)', re.M)

def read_gdk(sdk):
    out, seen = [], set()
    for f in sorted(glob.glob(os.path.join(sdk, 'Shared', '*', '*.cpp'))):
        for m in SIG.finditer(open(f, encoding='latin-1').read()):
            ret = (m.group(1) + m.group(2)).strip()
            if ret in ('return', 'else', 'new', 'delete'):
                continue
            args = ' '.join(m.group(4).split())
            if (m.group(3), args) not in seen:
                seen.add((m.group(3), args))
                out.append(dict(ret=ret, name=m.group(3), args=args))
    return out

def key(s):
    return re.sub(r'[^a-z0-9]', '', s.lower())

def arity(args):
    return 0 if args.strip() in ('', 'void') else len(args.split(','))

def main():
    sdk = os.path.join(sys.argv[1], 'Dark Basic Public Shared', 'Dark Basic Pro SDK')
    gdk = collections.defaultdict(list)
    for g in read_gdk(sdk):
        gdk[key(g['name'][2:])].append(g)
    alias = {'ELLIPSE': 'Elipse', 'SPACE$': 'Spaces'}
    table = []
    for c in read_rc(sdk):
        keyword = c['sym'] in ('?', '??') or 'H' in c['args']   # language keywords and array commands
        n = len(c['args'].replace('*', ''))
        cands = gdk.get(key(c['command']), []) + gdk.get(key(alias.get(c['command'], '')), [])
        hit = next((g for g in cands if arity(g['args']) == n), None)
        c['dll'] = c.pop('sym').lstrip('?').split('@')[0]
        c['keyword'] = keyword
        c['gdk'] = f"{hit['ret']} {hit['name']}({hit['args']})" if hit and not keyword else ''
        table.append(c)
    json.dump(table, open(os.path.join(os.path.dirname(__file__), 'commands.json'), 'w'), indent=1)
    print(len(table), 'commands written')

if __name__ == '__main__':
    main()
