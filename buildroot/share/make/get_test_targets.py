#!/usr/bin/env python3
"""
Get the builds used in GitHub CI, from ci_tests.ini

  get_test_targets.py                      List all targets, so we can run them locally
  get_test_targets.py --all                Get a job matrix with all tests
  get_test_targets.py --changed-since=REF  Get a job matrix for a PR, given its base
"""

import configparser, json, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

def read_ini(text):
    ini = configparser.ConfigParser(allow_no_value=True, delimiters='=', interpolation=None, strict=False)
    ini.optionxform = str
    ini.read_string(text)
    return ini

def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, text=True, check=True).stdout

def target_tests(target):
    tests = sorted(int(f.stem[7:]) for f in (ROOT / 'buildroot/tests' / target).glob('config-*.ini'))
    if not tests: sys.exit(f"Error: No tests for target '{target}'")
    return tests

def ini_sections(text):
    ini = read_ini(text)
    return {s: dict(ini[s]) for s in ini.sections()}

def changed_envs(names, changed):
    """Get the environments that use the given PlatformIO boards, variants, or sections, directly or with 'extends'"""
    sections = {}
    for f in (ROOT / 'ini').glob('*.ini'): sections.update(ini_sections(f.read_text()))
    def uses(name):
        section = sections.get(name)
        if not section: return False
        if name in changed or names & {section.get('board'), section.get('board_build.variant')}: return True
        return any(uses(s.strip()) for s in (section.get('extends') or '').split(','))
    return {s[4:] for s in sections if s.startswith('env:') and uses(s)}

def changed_tests(base):
    """Get the tests and targets changed since the base, and whether anything used by all builds has changed"""
    tests, parts, sections, shared = set(), set(), set(), False
    for line in git('diff', '--name-status', '--no-renames', base, 'HEAD').strip().split('\n'):
        if not line: continue
        status, path = line.split('\t', 1)
        if m := re.match(r'buildroot/tests/(\w+)/config-(\d+)\.ini', path):
            if status != 'D': tests.add((m[1], int(m[2])))
        elif m := re.match(r'buildroot/share/PlatformIO/(?:boards/([\w.-]+)\.json|variants/([^/]+)/)', path): parts.add(m[1] or m[2])
        elif path == 'ini/features.ini': pass   # See affected_tests.py
        elif status == 'M' and path == 'buildroot/share/make/ci_tests.ini':
            # A new target only needs its own tests. Any other change affects the selection.
            old, new = (ini_sections(text) for text in (git('show', f'{base}:{path}'), (ROOT / path).read_text()))
            added = new.pop('targets').keys() - old.pop('targets').keys()
            tests |= {(t, n) for t in added for n in target_tests(t)}
            if new != old: shared = True
        elif re.match(r'ini/[\w-]+\.ini', path):
            old = ini_sections(git('show', f'{base}:{path}')) if status == 'M' else {}
            new = ini_sections((ROOT / path).read_text()) if status != 'D' else {}
            sections |= {s for s in new if new[s] != old.get(s)}
        elif re.match(r'platformio\.ini|Makefile|\.github/workflows/ci-build-tests\.yml|buildroot/share/(PlatformIO/scripts|make)/|buildroot/bin/(run_tests|restore_configs)', path): shared = True
    envs = changed_envs(parts, sections) if parts or sections else set()
    tests |= {(t, n) for t in targets if t in envs for n in target_tests(t)}
    return {(t, n) for t, n in tests if t in targets}, shared

def select_tests(base, examples=None):
    """Get the tests to run for a PR"""
    import affected_tests as affected
    tests, shared = changed_tests(base)
    if shared: return tests | pr_tests, 'The build system changed. Using the whole PR set.'
    changed = [path for path in git('diff', '--name-only', base, 'HEAD').split('\n') if re.match(r'Marlin/|ini/features\.ini', path)]
    if not changed: return tests, ''
    envs = affected.pio_envs()
    try:
        picked, special, missed = affected.affected_tests(base, envs, [t for t in targets if t in envs], examples)
    except Exception as e:
        return tests | pr_tests, f'Unable to trace the changes, so using the whole PR set. {type(e).__name__}: {e}'
    split = lambda picked: {(t, int(n)) for t, n in (test.split(':') for test in picked)}
    changed, special = tests, split(special)
    tests = tests | split(picked) | {test for test in minimum if test[0] in envs}

    # Sweeping changes get the PR set, plus tests for any changed boards
    hals = {t: affected.get_envs(envs, [t])[t][0] for t in envs if t in targets}
    cost = lambda tests: sum(affected.test_cost(hals[t]) for t, n in tests if t in hals) + 35 * len({t for t, n in tests})
    if cost(tests) > cost(pr_tests):
        if cost(special) <= cost(pr_tests): changed = changed | special
        return changed | pr_tests, 'The changes affect too many tests. Using the whole PR set.'
    notes = ''
    if missed: notes = 'Changed lines not compiled by any test:\n' + '\n'.join(f'- `{line}`' for line in missed[:50])
    return tests, notes

def group_tests(tests):
    """Group tests into jobs by toolchain, using the names of the PR jobs"""
    import affected_tests as affected
    envs = affected.pio_envs()
    toolchain = lambda t: json.dumps([envs[t].get('platform'), envs[t].get('platform_packages')]) if t in envs else t
    homes, shared = {}, {}
    for name, items in pr_jobs.items():
        for target in items:
            homes[target] = name
            shared.setdefault(toolchain(target), name)
    groups = {}
    for target, num in sorted(tests, key=lambda t: (targets.index(t[0]), t[1])):
        name = homes.get(target) or shared.get(toolchain(target)) or target
        groups.setdefault(name, {}).setdefault(target, []).append(num)
    return [job(name, items) for name, items in groups.items()]

def job(name, tests):
    items = [f"{target}:{','.join(map(str, nums))}" for target, nums in tests.items()]
    return dict(name=name, target=next(iter(tests)), tests=' '.join(items))

def parse_tests(items):
    tests = {}
    for item in items.split():
        target, nums = item.split(':')
        tests[target] = [int(n) for n in nums.split(',')]
        for n in tests[target]:
            if target not in targets or n not in target_tests(target): sys.exit(f"Error: No test '{target}:{n}'")
    return tests

def flat(jobs): return {(target, n) for items in jobs for target, nums in items.items() for n in nums}

ini = read_ini(Path(__file__).with_name('ci_tests.ini').read_text())
targets = list(ini['targets'])
pr_jobs = {name: parse_tests(items) for name, items in ini['pr'].items()}
pr_tests = flat(pr_jobs.values())
minimum = flat([parse_tests(ini['minimum']['tests'])])

if __name__ == '__main__':
    arg = sys.argv[1] if len(sys.argv) > 1 else ''
    if not arg:
        print(' '.join(targets))
    elif arg == '--all':
        # The PR jobs, and the remaining tests of each target
        jobs = [job(name, tests) for name, tests in pr_jobs.items()]
        for target in targets:
            if rest := [n for n in target_tests(target) if (target, n) not in pr_tests]:
                jobs.append(job(target, {target: rest}))
        print(json.dumps(jobs))
    elif arg.startswith('--changed-since='):
        tests, notes = select_tests(arg.split('=', 1)[1], *sys.argv[2:3])
        jobs = group_tests(tests) if tests else []
        print(json.dumps(jobs))
        summary = [f"Running {len(tests)} tests in {len(jobs)} jobs", *(f"- {j['name']}: `{j['tests']}`" for j in jobs), '', notes]
        print('\n'.join(summary), file=sys.stderr)
    else:
        sys.exit(__doc__)
