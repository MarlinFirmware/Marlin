#!/usr/bin/env python3
"""
Find the build tests affected by a change, using only the C preprocessor

  affected_tests.py BASE [CONFIGURATIONS]  List the tests to run for the changes from BASE to HEAD

CONFIGURATIONS is a local clone of the Configurations repository. It is cloned if not given.
Used by get_test_targets.py. Requires g++ and PlatformIO.

 - Apply each test's config and preprocess it with the options of its PlatformIO environment.
 - Find which tests compile each changed line, or a line using a name that was changed or removed.
 - For a change to the configuration headers (Marlin/src/inc, pins) also find the tests that end up
   with different settings.
 - Pick the fewest tests that cover all of these, on both AVR and 32-bit.

This can't see the result of a static_assert, or a build that's too big for the board. Changed lines
that no test compiles are reported, so the caller can show them.
"""

import collections, configparser, importlib.util, json, multiprocessing, os, re, shutil, subprocess, sys, tempfile, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
JOBS = os.cpu_count() or 4
CXX = os.getenv('CXX', 'g++')
CONFIGS = ('Configuration.h', 'Configuration_adv.h')

# Macros from the compiler or framework that the configuration headers test
ARCH = dict(
    AVR='__AVR__ __AVR_ARCH__=6', DUE='ARDUINO_ARCH_SAM __SAM3X8E__', LPC1768='TARGET_LPC1768',
    TEENSY31_32='__MK20DX256__', TEENSY35_36='__MK64FX512__', TEENSY40_41='__IMXRT1062__ ARDUINO_TEENSY41',
    STM32='ARDUINO_ARCH_STM32', STM32F1='__STM32F1__ TARGET_STM32F1', SAMD21='__SAMD21__', SAMD51='__SAMD51__'
)
AVR_MCU = dict(megaatmega1280='ATmega1280', sanguino_atmega1284p='ATmega1284P', sanguino_atmega644p='ATmega644P', marlin_at90usb1286='AT90USB1286')

# Headers replaced by stubs, since they need the framework
STUBS = ['HAL/HAL.h', 'core/language.h', 'core/utility.h', 'core/mstring.h', 'core/serial.h', 'core/endianness.h', 'MarlinCore.h']

# The configuration headers, included by MarlinConfig.h
CONFIG_CHAIN = re.compile(r'src/(inc/(?!Warnings)|pins/|core/(macros|boards|drivers|types|multi_language|debug_section)\.h|HAL/platforms\.h|HAL/[^/]+/inc/|HAL/shared/fauxpins)|^[^/]*\.h$')
SOURCE = re.compile(r'Marlin/(src/.*\.(?:h|cpp|c)|Configuration.*\.h|Version\.h)$')

# Words too common to follow
COMMON = set('if for while switch return sizeof defined else do int void bool char float const static inline constexpr auto '
             'uint8_t int8_t uint16_t int16_t uint32_t int32_t TERN TERN_ TERN0 TERN1 ENABLED DISABLED ANY ALL NONE OPTARG OPTITEM '
             'PSTR GET_TEXT_F GET_TEXT CODE_N LIST_N NOMORE NOLESS WITHIN TEST'.split())
MAX_USES = 60

def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, check=True).stdout.decode('utf-8', 'replace')

def grep(ref, *args):
    """Search the sources at a commit. Get (file, line number, text) for each match."""
    found = subprocess.run(['git', '-C', str(ROOT), 'grep', '-nI', *args, ref, '--', 'Marlin/src/*.h', 'Marlin/src/*.cpp'], capture_output=True)
    for line in found.stdout.decode('utf-8', 'replace').split('\n'):
        if m := re.match(r'[^:]+:Marlin/([^:]+):(\d+):(.*)', line): yield m[1], int(m[2]), m[3]

def strip_comments(text):
    """Remove comments but keep the line numbering"""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/',
                  lambda m: m[0] if m[0][0] in '"\'' else re.sub(r'[^\n]', '', m[0]) or ' ', text, flags=re.S)

def marked_lines(text, lines):
    """Get the lines to mark for the given changed lines"""
    src = strip_comments(text).split('\n')
    count, marks = len(src), set()
    for i in lines:
        i = max(1, min(i, count))
        while i > 1 and src[i - 2].endswith('\\'): i -= 1       # The start of a continued line
        while i < count and not src[i - 1].strip(): i += 1      # Skip blanks and comments
        marks.add(i)
        if re.match(r'\s*#\s*(if|elif|else)', src[i - 1]):      # The code inside a changed condition
            while i < count and src[i - 1].endswith('\\'): i += 1
            if i < count: marks.add(i + 1)
    return marks

def add_marks(text, fid, lines, whole):
    """Put a marker before each given line. Unless 'whole' is set keep only the conditionals."""
    out, continued, keep = [], False, False
    for i, line in enumerate(strip_comments(text).split('\n'), 1):
        directive = not continued and line.lstrip().startswith('#')
        if not continued:
            if i in lines: out.append(f'__L_{fid}_{i}__')
            keep = directive and not re.match(r'\s*#\s*(include|error|warning|pragma)', line)
        out.append(line if whole or keep else '')
        continued = line.endswith('\\')
    return '\n'.join(out) + '\n'

def changes(base):
    """Get the changed lines of each file"""
    files, cur = {}, None
    for line in git('diff', '-U0', '--no-renames', '--no-color', base, 'HEAD').split('\n'):
        if m := re.match(r'diff --git a/.* b/(.*)$', line):
            cur = files[m[1]] = dict(lines=set(), new=set(), old=set(), added=[])
        elif m := re.match(r'@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@', line):
            old, olds, new, news = int(m[1]), int(m[2] or 1), int(m[3]), int(m[4] or 1)
            cur['old'] |= set(range(old, old + olds))
            cur['new'] |= set(range(new, new + news))
            cur['lines'] |= set(range(new, new + news)) or {new + 1}
        elif cur and line.startswith('+') and not line.startswith('+++ '): cur['added'].append(line[1:])
    return files

def pio_envs():
    """Get all PlatformIO environments with their inherited options"""
    config = json.loads(subprocess.run(['pio', 'project', 'config', '--json-output'], cwd=ROOT, capture_output=True, check=True).stdout)
    return {name[4:]: dict(items) for name, items in config if name.startswith('env:')}

def get_envs(envs, targets):
    """Get the HAL and the defines for each target"""
    result = {}
    for target in targets:
        env = envs[target]
        text = lambda key: ' '.join(env[key]) if isinstance(env.get(key), list) else str(env.get(key) or '')
        board = str(env.get('board') or '')
        hals = [h for h in re.findall(r'\+<src/HAL/(\w+)>', text('build_src_filter')) if h != 'shared']
        hal = hals[0] if hals else 'STM32'
        defines = re.findall(r'(?:^|\s)-D\s*([A-Za-z_]\w*(?:=[^\s\'"]+)?)', text('build_flags')) + ARCH.get(hal, '').split()
        if hal == 'AVR':
            defines.append(f"__AVR_{AVR_MCU.get(board, 'ATmega2560')}__")
            if 'usb' in target: defines.append('USBCON')
        elif hal == 'STM32':
            if m := re.search(r'(?:STM32|_)(F0|F1|F4|F7|G0|H7)', f'{board} {target}', re.I): defines.append(f'STM32{m[1].upper()}xx')
        result[target] = hal, [d for d in dict.fromkeys(defines) if not d.startswith('__MARLIN_FIRMWARE__')]
    return result

def make_config(args):
    """Apply a test's config.ini to a copy of the default configuration"""
    tree, test, out, examples = args
    target, num = test.split(':')
    (out / 'Marlin').mkdir(parents=True)
    for f in CONFIGS: shutil.copy(tree / 'Marlin' / f, out / 'Marlin')
    os.chdir(out)

    # Outside of PlatformIO there is no 'pioutil'
    sys.modules['pioutil'] = type(sys)('pioutil')
    sys.modules['pioutil'].is_pio_build = lambda: False
    spec = importlib.util.spec_from_file_location('configuration', tree / 'buildroot/share/PlatformIO/scripts/configuration.py')
    script = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(script)

    def fetch_example(path):
        path = path.split('@')[0].strip().rstrip('/')
        for f in CONFIGS:
            src = examples / 'config' / path / f
            if src.exists(): shutil.copy(src, Path('Marlin', f))
        return True
    script.fetch_example = fetch_example

    ini = configparser.ConfigParser()
    ini.read(tree / f'buildroot/tests/{target}/config-{int(num):02d}.ini', encoding='utf-8')
    script.apply_config_ini(ini)

class Tree:
    """The sources at a commit, with the configuration of every test"""
    def __init__(self, ref, dest, targets, examples):
        self.src, self.dest, self.runs = dest / 'tree', dest, 0
        self.src.mkdir(parents=True)
        tar = subprocess.Popen(['git', '-C', str(ROOT), 'archive', ref, 'Marlin', 'buildroot/tests', 'buildroot/share/PlatformIO/scripts'], stdout=subprocess.PIPE)
        subprocess.run(['tar', 'x', '-C', str(self.src)], stdin=tar.stdout, check=True)
        if tar.wait(): raise RuntimeError(f"Can't get the sources at {ref}")

        self.tests = [f'{t}:{int(f.stem[7:])}' for t in targets for f in sorted((self.src / 'buildroot/tests' / t).glob('config-*.ini'))]
        with multiprocessing.get_context('spawn').Pool(JOBS) as pool:
            pool.map(make_config, [(self.src, t, self.config(t), examples) for t in self.tests], chunksize=4)

    def config(self, test): return self.dest / 'config' / test.replace(':', '_')

    def read(self, f): return (self.src / 'Marlin' / f).read_text(errors='replace')

    def preprocess(self, marks, envs):
        """Preprocess all tests. Get the final macros, the marked lines that are compiled, and the errors."""
        self.runs += 1
        top = self.dest / f'run{self.runs}'
        self.ids = {f: i for i, f in enumerate(sorted(marks))}
        extra, chain = [], {'src/pins/pins.h': set()}
        for f, lines in marks.items():
            if CONFIG_CHAIN.search(f): chain[f] = lines
            else: extra.append((f, add_marks(self.read(f), self.ids[f], lines, False)))

        def make_copy(i):
            base = top / str(i) / 'Marlin'
            base.mkdir(parents=True)
            shutil.copy(self.src / 'Marlin/Version.h', base)
            skip = lambda d, names: [n for n in names if not n.endswith('.h') and not Path(d, n).is_dir()]
            for d in ('inc', 'pins', 'core', 'HAL'): shutil.copytree(self.src / 'Marlin/src' / d, base / 'src' / d, ignore=skip)
            os.symlink(self.src / 'Marlin/src/lcd', base / 'src/lcd')
            for f, lines in chain.items():
                if '/' not in f: continue
                text = add_marks(self.read(f), self.ids.get(f, 0), lines, True)
                # Skip the check for the right environment
                if f == 'src/pins/pins.h': text = f'#define __MARLIN_DEPS__\n{text}\n#undef __MARLIN_DEPS__\n'
                (base / f).write_text(text)
            # Leave out everything that needs the framework
            for f in (base / 'src/HAL').glob('*/**/*.h'):
                text = f.read_text(errors='replace')
                if f.name in ('timers.h', 'spi_pins.h') and f.parent.name != 'shared': f.write_text('')
                elif '#include <' in text: f.write_text(re.sub(r'(?m)^\s*#\s*include <.*', '', text))
            for f in STUBS: (base / 'src' / f).write_text('#pragma once\n' + ('#include "shared/fauxpins.h"\n' if f == 'HAL/HAL.h' else ''))
            return top / str(i)

        lock = threading.Lock()
        def run(test):
            hal, defines = envs[test.split(':')[0]]
            with lock: cwd = free.pop()
            try:
                for f in CONFIGS: shutil.copy(self.config(test) / 'Marlin' / f, cwd / 'Marlin')
                unit = ['#include "Marlin/src/inc/MarlinConfig.h"', '__CONFIG_END__']
                unit += [text for f, text in extra if in_hal(f, hal)]
                done = subprocess.run([CXX, '-E', '-dD', '-P', '-w', '-x', 'c++', '-std=gnu++17', '-D__MARLIN_FIRMWARE__', *[f'-D{d}' for d in defines], '-I.', '-'],
                                      input='\n'.join(unit) + '\n', capture_output=True, text=True, errors='replace', cwd=cwd)
            finally:
                with lock: free.append(cwd)
            macros = {}
            config, end, _ = done.stdout.partition('__CONFIG_END__')
            if not end: raise RuntimeError(f"Can't preprocess {test}: {done.stderr[-500:]}")
            for line in config.split('\n'):
                if m := re.match(r'#define (\w+)(\(.*?\))? ?(.*)', line): macros[m[1]] = (m[2] or '') + m[3]
                elif line.startswith('#undef '): macros.pop(line[7:].strip(), None)
            live = {(int(f), int(n)) for f, n in re.findall(r'__L_(\d+)_(\d+)__', done.stdout)}
            return macros, live, set(re.findall(r'error: (.*)', done.stderr))

        with ThreadPoolExecutor(JOBS) as pool:
            free = list(pool.map(make_copy, range(JOBS)))
            results = list(pool.map(run, self.tests))
        shutil.rmtree(top)
        self.macros, self.live, self.errors = ({t: r[i] for t, r in zip(self.tests, results)} for i in range(3))

def in_hal(f, hal):
    m = re.match(r'src/HAL/([^/]+)/', f)
    return not m or m[1] in (hal, 'shared')

def changed_names(files, head, base):
    """Get the names that are declared on changed lines, or removed from a header"""
    names = set()
    words = lambda text: set(re.findall(r'\b[A-Za-z_]\w{3,}\b', text))
    for f, c in files.items():
        old = strip_comments(git('show', f'{base}:Marlin/{f}')) if c['old'] else ''
        new = strip_comments(head.read(f)) if (head.src / 'Marlin' / f).exists() else ''
        pick = lambda text, lines: [line for n, line in enumerate(text.split('\n'), 1) if n in lines]
        removed, added = pick(old, c['old']), pick(new, c['new'])
        declared, defines = set(), set()
        for line in removed + (added if f.endswith('.h') else []):
            if re.match(r'\s*(return|case|else|if)\b', line): continue
            # A name that starts the line is a call, unless it's a constructor
            if (m := re.match(r'\s*(\w+)\s*\(', line)) and not re.search(rf'\b(class|struct)\s+{m[1]}\b', old + new): continue
            m = re.match(r'\s*#\s*define\s+(\w+)', line) or re.match(r'\s*typedef\b.*?(\w+)\s*;', line) or re.match(r'\s*(?:[\w:<>,*&\s]+?[\s*&:])(\w+)\s*(?:\(|\[|=|;|\{)', line)
            if m and len(m[1]) > 3:
                declared.add(m[1])
                if line.lstrip().startswith('#'): defines.add(m[1])
        gone = words('\n'.join(line for line in removed if not re.match(r'\s*#\s*(if|elif)', line))) - words(new)
        if not f.endswith('.h'): names |= gone & declared
        elif CONFIG_CHAIN.search(f): names |= gone | (declared - defines)   # Macros are compared for each test
        else: names |= gone | declared
    return names - COMMON

def find_includers(headers, ref):
    """Get the places that include each header, and so on up to the sources"""
    places = collections.defaultdict(list)
    for f, n, text in grep(ref, '#include *"'):
        if m := re.search(r'#include *"([^"]+)"', text): places[os.path.basename(m[1])].append((f, n, m[1]))
    found, todo = {}, list(headers)
    while todo:
        header = todo.pop()
        if header in found: continue
        found[header] = [(f, n) for f, n, path in places[os.path.basename(header)]
                         if os.path.normpath(os.path.join(os.path.dirname(f), path)) == header]
        todo += [f for f, n in found[header] if f.endswith('.h') and not CONFIG_CHAIN.search(f)]
    return found

def test_cost(hal):
    """Get the typical time for a test, in seconds"""
    return 25 if hal in ('AVR', 'DUE', 'TEENSY31_32', 'TEENSY35_36', 'TEENSY40_41') else 65

def pick_tests(groups, cost, setup=35):
    """Pick the cheapest tests so that each group has at least one. A job for a new target takes extra time to set up."""
    picked, rest = set(), set(groups)
    while rest:
        used = {t.split(':')[0] for t in picked}
        count = collections.Counter(t for group in rest for t in group)
        best = max(count, key=lambda t: (count[t] / (cost(t) + (0 if t.split(':')[0] in used else setup)), t))
        picked.add(best)
        rest = {group for group in rest if best not in group}
    for test in sorted(picked, key=lambda t: (-cost(t), t)):
        if all(group & (picked - {test}) for group in groups): picked.discard(test)
    return picked

def affected_tests(base, envs, targets, examples=None):
    """
    Get the tests to run for the changes since 'base', the tests that cover just the
    changes to boards and HALs, and the changed lines that no test compiles
    """
    diff = changes(base)
    files = {path[7:]: c for path, c in diff.items() if SOURCE.match(path)}
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp).resolve()
        if not examples:
            examples = tmp / 'examples'
            branch = os.getenv('CONFIG_BRANCH') or 'bugfix-2.1.x'
            subprocess.run(['git', 'clone', '-q', '--depth', '1', '--branch', branch, 'https://github.com/MarlinFirmware/Configurations.git', str(examples)], check=True)

        envs = get_envs(envs, targets)
        head = Tree('HEAD', tmp / 'head', targets, Path(examples).resolve())
        marks, wanted = collections.defaultdict(set), []
        def want(changed, f, lines, only=None):
            for n in marked_lines(head.read(f), lines):
                marks[f].add(n)
                wanted.append((changed, f, n, only))

        for f, c in files.items():
            # The configurations are compared below
            if '/' in f and (head.src / 'Marlin' / f).exists(): want(True, f, c['lines'])

        # Compare the final settings of each test
        groups, differ = set(), {}
        if any(CONFIG_CHAIN.search(f) for f in files):
            old = Tree(base, tmp / 'base', targets, Path(examples).resolve())
            old.preprocess({}, envs)
            head.preprocess({}, envs)
            for test in set(head.tests) & set(old.tests):
                a, b = old.macros[test], head.macros[test]
                for name in a.keys() | b.keys():
                    if a.get(name) != b.get(name) and not re.match(r'STRING_DIST|__|.*_H$', name):
                        differ.setdefault(name, collections.defaultdict(set))[a.get(name), b.get(name)].add(test)
                if head.errors[test] - old.errors[test]: groups.add(frozenset([test]))
            for values in differ.values():
                groups |= {frozenset(tests) for tests in list(values.values())[:6]}

        # Find the code that uses the changed names and settings
        names = changed_names(files, head, base) | set(differ)
        uses = collections.defaultdict(list)
        if names:
            (tmp / 'names').write_text('\n'.join(sorted(names)) + '\n')
            for f, n, text in grep('HEAD', '-wF', '-f', str(tmp / 'names')):
                if '/language/' in f or f.startswith('src/pins/'): continue
                for name in names & set(re.findall(r'\w+', text.split('//')[0])): uses[name].append((f, n))
        for name, places in uses.items():
            # A common name is probably used for many things. If not, any build will find the mistake.
            if name not in differ and len(places) > MAX_USES: continue
            only = frozenset().union(*differ[name].values()) if name in differ else None
            for f, n in places:
                if not (only and f.startswith('src/inc/')): want(False, f, [n], only)

        # A header is only compiled where something includes it
        includers = find_includers([f for f in marks if f.endswith('.h') and not CONFIG_CHAIN.search(f)], 'HEAD')
        for places in includers.values():
            for f, n in places: marks[f].add(n)

        head.preprocess(marks, envs)

        known = {}
        def compiled(f, test):
            if f not in includers: return True
            if (f, test) not in known:
                known[f, test] = False
                if (m := re.match(r'src/lcd/language/language_(\w+)\.h', f)) and m[1] != 'en':
                    known[f, test] = any(m[1] == head.macros[test].get(f'LCD_LANGUAGE{n}', '') for n in ('', '_2', '_3', '_4', '_5'))
                else:
                    known[f, test] = not includers[f] or any((head.ids[g], n) in head.live[test] and compiled(g, test) for g, n in includers[f])
            return known[f, test]

        missed, special = [], set()
        for changed, f, n, only in set(wanted):
            tests = {t for t in head.tests if (head.ids[f], n) in head.live[t] and in_hal(f, envs[t.split(':')[0]][0])
                     and (only is None or t in only) and compiled(f, t)}
            if changed and not tests and not re.match(r'\s*#\s*(error|warning)', head.read(f).split('\n')[n - 1]): missed.append(f'{f}:{n}')
            avr = frozenset(t for t in tests if envs[t.split(':')[0]][0] == 'AVR')
            groups |= {avr, frozenset(tests - avr)} - {frozenset()}
            if changed and tests and re.match(r'src/(pins|HAL)/', f): special.add(frozenset(tests))

        # Changes to the libraries and sources of a feature
        for line in diff.get('ini/features.ini', {}).get('added', []):
            if m := re.match(r'([^\s;#=]+)\s*=', line):
                tests = {t for t in head.tests if any(re.fullmatch(m[1], name) for name in head.macros[t])}
                avr = frozenset(t for t in tests if envs[t.split(':')[0]][0] == 'AVR')
                groups |= {avr, frozenset(tests - avr)} - {frozenset()}

    cost = lambda t: test_cost(envs[t.split(':')[0]][0])
    return pick_tests(groups, cost), pick_tests(special, cost), sorted(missed, key=lambda m: (m.split(':')[0], int(m.split(':')[1])))

if __name__ == '__main__':
    if len(sys.argv) < 2: sys.exit(__doc__)
    from get_test_targets import targets
    picked, _, missed = affected_tests(sys.argv[1], pio_envs(), targets, *sys.argv[2:3])
    print('\n'.join(sorted(picked)))
    for line in missed: print(f'Not compiled by any test: {line}', file=sys.stderr)
