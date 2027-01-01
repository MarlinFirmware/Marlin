#!/usr/bin/env python3
"""
planner_bench.py - Run the D8 planner benchmark on a board and compare results.

  planner_bench.py run --port PORT --tag NAME [--out DIR] [--baud 115200] [--quick] [--fix-eeprom]
  planner_bench.py compare DIR/base.json DIR/pr.json ...

'run' needs firmware built with MARLIN_DEV_MODE (for D8). The board resets when the
port opens. Results go to DIR/NAME.json, with the full serial log in DIR/NAME.log.
P1 streams moves with the steppers running, so axes move if motors are connected.

--fix-eeprom: if the boot log reports an EEPROM error (e.g., after changing the
leveling type), send M502 + M500. This replaces the saved settings with defaults!

'compare' prints the main numbers per result file, with percentages relative to
the first file. Requires pyserial for 'run' (included with PlatformIO).
"""
import argparse, json, re, sys, time
from pathlib import Path

def suite(quick):
    speeds = (150,) if quick else (50, 100, 150, 200, 300, 400)
    cmds  = [f'D8 P0 S{s} N400 L60 F100 E T' for s in (0, 1)]
    cmds += [f'D8 P1 S{s} N2000 L0.5 F{f} E T' for s in (0, 1) for f in speeds]
    cmds += [f'D8 P1 S{s} N400 L5 F300 E T' for s in (0, 1)]
    return cmds

def run(args):
    import serial
    out = Path(args.out); out.mkdir(parents=True, exist_ok=True)
    log = open(out / f'{args.tag}.log', 'w')
    ser = serial.Serial(args.port, args.baud, timeout=0.5)

    def readline():
        l = ser.readline().decode(errors='replace').strip()
        if l: log.write(l + '\n'); log.flush()
        return l

    def read_until_ok(timeout):
        lines, t0 = [], time.time()
        while time.time() - t0 < timeout:
            l = readline()
            if not l: continue
            if l == 'start': raise RuntimeError('The board reset (stack overflow?). See ' + log.name)
            lines.append(l)
            if l.startswith('ok'): return lines
        raise TimeoutError(f'No "ok" in {timeout}s. Last lines: {lines[-5:]}')

    try:
        # Collect the boot log until the board goes quiet, then sync with M115
        boot, t0, last = [], time.time(), time.time()
        while time.time() - t0 < 20 and time.time() - last < 3:
            l = readline()
            if l: boot.append(l); last = time.time()
        ser.reset_input_buffer()
        ser.write(b'M115\n')
        read_until_ok(10)

        if any('EEPROM' in l and 'error' in l.lower() for l in boot):
            if args.fix_eeprom:
                for c in ('M502', 'M500'):
                    ser.write((c + '\n').encode())
                    read_until_ok(20)
                print('EEPROM error at boot: saved defaults (M502, M500)')
            else:
                print('EEPROM error at boot: running with defaults. --fix-eeprom saves them.')

        results = []
        for cmd in suite(args.quick):
            print('>>', cmd, flush=True)
            log.write('>> ' + cmd + '\n')
            ser.write((cmd + '\n').encode())
            count = len(results)
            for l in read_until_ok(300):
                if re.match(r'D8 P[01] (moves|segments):', l):
                    print('  ', l, flush=True)
                    d = {k: float(v) for k, v in re.findall(r'([\w/]+):([-\d.]+)', l)}
                    d['cmd'] = cmd
                    results.append(d)
                elif 'Unknown command' in l:
                    sys.exit(f'{l}\nD8 needs firmware built with MARLIN_DEV_MODE.')
                elif 'requires' in l:
                    sys.exit(l)
            if len(results) == count:
                sys.exit('No D8 result. Is the firmware built with MARLIN_DEV_MODE and does it include D8?')
        (out / f'{args.tag}.json').write_text(json.dumps(results, indent=1))
        print(f'{len(results)} results -> {out / args.tag}.json')
    finally:
        ser.close()

def feedrate(cmd): return float(re.search(r' F([\d.]+)', cmd).group(1))

def summarize(path):
    r = json.loads(Path(path).read_text())
    def pick(prefix): return [x for x in r if x['cmd'].startswith(prefix)]
    if not pick('D8 P0 S0') or not pick('D8 P0 S1'): sys.exit(f'{path}: missing D8 P0 results')
    def avg(v): return sum(v) / len(v) if v else 0
    p0, p0off = pick('D8 P0 S1')[0], pick('D8 P0 S0')[0]
    # Streams at F150 and above are limited by the planner, not the feedrate
    sat    = [x['ms'] for x in pick('D8 P1 S1 N2000') if feedrate(x['cmd']) >= 150]
    satoff = [x['ms'] for x in pick('D8 P1 S0 N2000') if feedrate(x['cmd']) >= 150]
    l5 = pick('D8 P1 S1 N400')
    return dict(name=Path(path).stem, blocks=int(p0['blocks']), us_move=p0['us/move'], us_block=p0['us/block'],
                level_us=p0['us/block'] - p0off['us/block'], sat=avg(sat), satoff=avg(satoff),
                l5=l5[0]['ms'] if l5 else 0)

def compare(args):
    rows = [summarize(p) for p in args.files]
    ref = rows[0]
    def pct(v, r): return f' ({(v / r - 1) * 100:+.1f}%)' if r and v != r else ''
    print(f"{'result':18} {'blocks':>6} {'ms/move':>16} {'us/block':>8} {'leveling us/block':>17}"
          f" {'stream leveled s':>17} {'stream unleveled s':>18} {'5mm F300 s':>10}")
    for d in rows:
        print(f"{d['name']:18} {d['blocks']:6} {d['us_move']/1000:7.2f}{pct(d['us_move'], ref['us_move']):>9}"
              f" {d['us_block']:8.0f} {d['level_us']:17.0f} {d['sat']/1000:8.2f}{pct(d['sat'], ref['sat']):>9}"
              f" {d['satoff']/1000:18.2f} {d['l5']/1000:10.2f}")

def main():
    ap = argparse.ArgumentParser(description='Run and compare the D8 planner benchmark.')
    sub = ap.add_subparsers(dest='action', required=True)
    r = sub.add_parser('run', help='run the benchmark suite on a board')
    r.add_argument('--port', required=True, help='serial port, e.g. /dev/ttyACM0 or COM3')
    r.add_argument('--tag', required=True, help='name for this firmware build')
    r.add_argument('--out', default='bench-results', help='results folder (default: bench-results)')
    r.add_argument('--baud', type=int, default=115200)
    r.add_argument('--quick', action='store_true', help='stream at one speed only')
    r.add_argument('--fix-eeprom', action='store_true', help='save defaults if the EEPROM is invalid')
    c = sub.add_parser('compare', help='compare result files (the first is the reference)')
    c.add_argument('files', nargs='+')
    args = ap.parse_args()
    try:
        run(args) if args.action == 'run' else compare(args)
    except (RuntimeError, TimeoutError) as e:
        sys.exit(str(e))

if __name__ == '__main__':
    main()
