"""Builds and runs dgkc's test programs and compares what they print with the expected output.

  python run_tests.py [--dgkc <dgkc executable>] [--build-dir <dir>] [test names...]

Each test is a DarkBASIC program (name.dba) with its expected console output (name.expected)
and, if the program ends with a runtime error, its expected error output (name.stderr).
The program runs with DGKC_ECHO=1, which makes PRINT write to the console as well, and
DGK_NO_DIALOGS=1, which writes message boxes (runtime errors) to stderr, and DGK_WINDOWED=1,
which keeps the window whatever the project's graphics mode; lines the
library prints itself (starting with "DarkGameKit") and spaces at line ends are ignored.
Every test is built twice: as usual, and with the IDE debugger's hooks (--debugger), which
must not change what the program does when it runs without the debugger.
"""
import argparse, glob, os, re, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.abspath(os.path.join(here, '..', '..'))


def find_dgkc():
    for config in ('Release', 'Debug'):
        for name in ('dgkc.exe', 'dgkc'):
            path = os.path.join(root, 'compiler', 'DarkBasicCompiler', 'bin', config, 'net10.0', name)
            if os.path.exists(path):
                return [path]
    return ['dotnet', 'run', '--project', os.path.join(root, 'compiler', 'DarkBasicCompiler'), '--']


def read_lines(text):
    return [l.rstrip() for l in text.splitlines() if not l.startswith('DarkGameKit')]


def expected_lines(path):
    return read_lines(open(path).read()) if os.path.exists(path) else []


def run_test(dgkc, test, build_dir, extra):
    """Builds and runs one test; returns a list of problems (empty: it passed)."""
    name = os.path.splitext(os.path.basename(test))[0]
    cmd = dgkc + [test, '--build', '--dgk', root] + extra
    if build_dir:
        cmd += ['--build-dir', build_dir]
    build = subprocess.run(cmd, capture_output=True, text=True)
    m = re.search(r'dgkc: built (.+)', build.stdout)
    if build.returncode != 0 or not m:
        return ['build failed', build.stdout[-3000:], build.stderr[-3000:]]
    env = dict(os.environ, DGKC_ECHO='1', DGK_NO_DIALOGS='1', DGK_WINDOWED='1')
    env.pop('DGK_DEBUGGER', None)
    try:
        run = subprocess.run([m.group(1).strip()], cwd=here, env=env, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return ['timed out']
    # stdout against name.expected; stderr (runtime errors) against name.stderr if it exists
    checks = [('', read_lines(run.stdout), expected_lines(os.path.join(here, name + '.expected')))]
    stderr_file = os.path.join(here, name + '.stderr')
    if os.path.exists(stderr_file):
        checks.append(('stderr ', read_lines(run.stderr), expected_lines(stderr_file)))
    differences = []
    for what, lines, expected in checks:
        for i in range(max(len(lines), len(expected))):
            got = lines[i] if i < len(lines) else '<missing>'
            want = expected[i] if i < len(expected) else '<missing>'
            if got != want:
                differences.append(f'  {what}line {i + 1}: got {got!r}, expected {want!r}')
    if differences:
        differences.insert(0, f'exit {run.returncode}')
        if len(checks) == 1 and run.stderr.strip():
            differences.append('  stderr: ' + run.stderr.strip()[-1000:])
    return differences


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dgkc')
    ap.add_argument('--build-dir')
    ap.add_argument('tests', nargs='*')
    args = ap.parse_args()
    dgkc = [args.dgkc] if args.dgkc else find_dgkc()

    tests = sorted(glob.glob(os.path.join(here, '*.dba')))
    if args.tests:
        tests = [t for t in tests if os.path.splitext(os.path.basename(t))[0] in args.tests]
    runs = failed = 0
    for test in tests:
        name = os.path.splitext(os.path.basename(test))[0]
        for label, extra in (('', []), (' (debugger build)', ['--debugger'])):
            runs += 1
            problems = run_test(dgkc, test, args.build_dir, extra)
            if problems:
                failed += 1
                print(f'FAIL {name}{label}: {problems[0]}')
                for p in problems[1:]:
                    print(p)
            else:
                print(f'ok   {name}{label}')
    print(f'{runs - failed} of {runs} passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
