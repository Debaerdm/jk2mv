#!/usr/bin/env python3
"""svramp.py -- dedicated server load against the number of bots (BM-8, BM-9).

Starts jk2mvded on a map, adds bots in steps (none, then 8, 16, 24 and 31 by
default) and, once each step has settled, reads what its server frames cost
over the step with ``serverstats`` (through rcon). For every run it prints a
line per step and where the 99th percentile of the frame time crosses 25 %,
50 % and 100 % of the frame budget (1000 / sv_fps ms): past 100 %, the server
falls behind and runs catch-up frames.

usage:
  svramp.py <jk2mvded> [--basepath DIR] [--out DIR] [--maps ffa_bespin,...]
            [--fps 20,40] [--bench 1] [--steps 0,8,16,24,31] [--settle 10]
            [--measure 30] [--runs 1] [--set NAME VALUE]... [--port 29070]
            [--statslog 1] [--retries 2] [--priority normal]

  --basepath  fs_basepath: the folder whose base/ holds the retail assets0,
              assets1, assets2 and assets5.pk3 (and the jk2mv game modules
              when the build has native ones). Default: jk2mvded's folder.
  --out       results folder (default: svramp-<date>-<time>). Each run gets
              <out>/<run>/ with its fs_homepath, home/: home/svstats.csv
              (sv_statsLog: a line per second, see CVARS.rst) and
              home/base/qconsole.log, and the serverstats output of each
              step.
  --maps, --fps, --bench
              lists: one run for each map, sv_fps and sv_benchBotSnapshots
              value, in that order, --runs times each. Bots need the map's
              routes (botroutes/<map>.wnt): the retail ffa_, ctf_ and duel_
              maps have them.
  --bench 1   (default) sv_benchBotSnapshots 1: each bot's snapshot is also
              encoded as for a human client and counted in serverstats, so
              the ramp includes the snapshot encoding a server full of
              players does. 0 leaves it out (what a bot really costs).
              Needs a jk2mvded that has the cvar (it prints a warning and
              the snapshot columns stay at 0 otherwise).
  --steps     bot counts to measure at, increasing. 31 leaves a slot free of
              the 32 (sv_maxclients 32 by default).
  --settle    seconds between the last bot of a step and the measure: the
              bots spawn and spread over the map.
  --measure   seconds of frames that each step's serverstats sums up.
  --set NAME VALUE
              extra cvar for every run, set before the map loads, for
              example the 40 Hz competitive settings (see sv_fps in
              CVARS.rst): --fps 40 --set sv_maxSnaps 40
              --set sv_enforceSnaps 1 --set sv_minRate 50000
  --skill     bot skill (1-5, default 4); --bots NAME,... the bots to add,
              in order, cycling when there are more steps than names
              (default: the 28 bots of the retail game).
  --statslog  sv_statsLog (default 1). It writes a line to the disk every
              second, in the server frame: where the disk stalls (other
              processes writing a lot), that frame waits. 0 leaves it out.
  --retries   measures a disturbed step (see below) again, up to this many
              more times (default 2); the earlier outputs are kept aside.
  --priority  normal (default) or above: runs the server above normal
              priority, so the other processes of a busy machine take less
              of its time (Windows; elsewhere it needs the right to raise a
              priority and says so otherwise).
  --port, --ip
              net_port and net_ip of the server (default 29070 on
              127.0.0.1: nothing leaves the machine). Rcon goes there too.
  --timeout   seconds to wait for the server to answer after starting.

examples:
  python3 tools/bench/svramp.py /opt/jk2mv/jk2mvded --basepath /opt/jk2 \\
      --maps ffa_bespin,ffa_ns_streets --fps 20,40
  py -3 tools\\bench\\svramp.py C:\\jk2mv\\jk2mvded.exe --maps ffa_bespin --fps 40 \\
      --set sv_maxSnaps 40 --set sv_enforceSnaps 1 --set sv_minRate 50000

Writes <out>/steps.csv (one line per step of every run: config, frame time
avg/p50/p95/p99/max, each stage's average and p99, load, frames over budget,
catch-up frames, snapshots per second, KB/s, entities per snapshot, full and
fallback snapshots, how busy the whole machine was, why a step looks
disturbed, how many measures it took, and when the one kept began and
ended), <out>/seconds.csv (the
sv_statsLog lines of every step's measure, with the run and the step in
front) and <out>/report.txt (the tables printed at the end).

What the ramp takes care of (docs/ROADMAP.md, section 5):
  - dedicated 1: a LAN server, no heartbeats to the public masters;
  - sv_hibernateFps 0: bots are not players, and a server without players
    would otherwise hibernate at 4 frames a second;
  - the cvars go through an exec'd file: the engine drops '+' arguments past
    32, and its command line is cut at 1023 characters;
  - the bots of a step come from an exec'd file, 10 server frames apart:
    bots added in the same frame overflow the reliable commands and get
    kicked, and rcon takes a packet a second from an address (after 10 at
    once), so the ramp sends at most one a second;
  - g_gametype 0, fraglimit 0, timelimit 0: the match never ends;
  - logfile 1, and the console output kept off the disk (a hidden console
    on Windows, dropped elsewhere): a write that waits for the disk holds
    the frame up, and logfile 2 writes each line at once;
  - a fatal error (ERR_DROP) still exits with code 0: the log is checked.

Bots do not cost what players do: they think in the game frame (botai) and
send no packets, and without sv_benchBotSnapshots nothing is encoded for
them. With it, each bot is paced like a client with the bot's "snaps" (its
userinfo through sv_minSnaps, sv_maxSnaps and sv_enforceSnaps: 20 a second
for the retail bots, sv_fps with sv_enforceSnaps 1) and a rate that never
holds a snapshot back, and deltas from the last snapshot encoded for it,
like a client that acknowledges each snapshot before the next one; their
snapshots are built each server frame whatever the setting, as the bots'
AI reads them. Packets, the netchan and the rate are not covered: only real
clients do that (BM-10).

The times are wall-clock times: other processes on the machine stretch
them, the average and the maximum most; the median (p50) and the p99 move
less. The "machine" column says how busy all the CPUs were during each step.
A step is disturbed when it lost more than 1 % of its frames (the server
stalled, then caught up), or when the machine was nearly saturated (95 %
of all its CPUs or more): it is measured again (--retries), and marked '!'
if it still is. Short stalls show as catch-up frames. Compare numbers taken on a quiet machine, and
repeat runs (--runs) to see the spread.

Needs Python 3.5 or later and nothing else (Windows, Linux and macOS), and a
jk2mvded that has serverstats.
"""

import argparse
import binascii
import csv
import datetime
import os
import re
import socket
import subprocess
import sys
import time

# the 28 bots of the retail game, in a fixed order so runs add the same bots
RETAIL_BOTS = ('Desann', 'Tavion', 'Shadowtrooper', 'Reborn', 'Galak', 'Reelo', 'Chiss', 'Krussk',
               'Ak-Buz', 'Beedo', 'Lieutenant_Cabbel', 'IW-323', 'SP-597', 'SW-967', 'TK-421', 'Luke',
               'Kyle', 'Jedi_Trainer', 'Morgan', 'Jedi', 'Jan', 'Mon_Mothma', 'Prisoner',
               'Bespin_Officer', 'Rebel', 'Ree-Yees', 'Lando', 'Ugnaught')

# serverstats stages, in its order
STAGES = ('packets', 'pings', 'botai', 'game', 'snapbuild', 'snapsend', 'other', 'total')

# p99 thresholds reported, in percent of the frame budget
THRESHOLDS = (25, 50, 100)

# Com_Error banners, crash handler, overflows (bots kicked for 'Server command overflow')
FATAL_MARKERS = ('********************\nERROR', 'Server crashed', 'recursive error', 'overflow')

OOB = b'\xff\xff\xff\xff'
ADD_WAIT = 10           # server frames between two bots
RCON_INTERVAL = 1.1     # seconds between two rcon packets: the server takes one a second
FRAMES_KEPT = 0.99      # below this share of the frames a step should have, it stalled
MACHINE_BUSY = 95.0     # percent of all the CPUs: other processes slow the server down

# Windows process creation flags
CREATE_NEW_CONSOLE = 0x00000010
ABOVE_NORMAL_PRIORITY_CLASS = 0x00008000


def die(msg):
    sys.stderr.write('svramp: %s\n' % msg)
    sys.exit(2)


def int_list(text):
    try:
        return [int(v) for v in text.split(',') if v.strip()]
    except ValueError:
        raise argparse.ArgumentTypeError('expected numbers separated by commas: %r' % text)


def name_list(text):
    names = [v.strip() for v in text.split(',') if v.strip()]
    for n in names:
        if not re.match(r'^[A-Za-z0-9_.\-]+$', n):
            raise argparse.ArgumentTypeError('not a plain name: %r' % n)
    return names


# --------------------------------------------------------------------------
# how busy the machine is: share of all the CPUs, between two samples
# --------------------------------------------------------------------------

def cpu_times():
    """(busy, total) CPU time of the whole machine so far, in any unit, or
    None where it isn't known."""
    if os.name == 'nt':
        import ctypes

        class FILETIME(ctypes.Structure):
            _fields_ = [('low', ctypes.c_uint32), ('high', ctypes.c_uint32)]

        idle, kernel, user = FILETIME(), FILETIME(), FILETIME()
        if not ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
            return None
        val = [(t.high << 32) | t.low for t in (idle, kernel, user)]
        # kernel time includes the idle time
        return val[1] - val[0] + val[2], val[1] + val[2]
    try:
        with open('/proc/stat') as f:
            fields = [int(v) for v in f.readline().split()[1:]]
    except (IOError, OSError, ValueError):
        return None
    idle = fields[3] + (fields[4] if len(fields) > 4 else 0)    # idle + iowait
    return sum(fields) - idle, sum(fields)


def cpu_busy_percent(start, end):
    if start is None or end is None or end[1] <= start[1]:
        return None
    return 100.0 * (end[0] - start[0]) / (end[1] - start[1])


# --------------------------------------------------------------------------
# rcon
# --------------------------------------------------------------------------

class Rcon(object):
    def __init__(self, ip, port, password):
        self.addr = (ip, port)
        self.password = password
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((ip, 0))
        self.last_send = 0.0

    def close(self):
        self.sock.close()

    def _drain(self):
        self.sock.setblocking(False)
        try:
            while True:
                self.sock.recvfrom(65536)
        except (socket.error, OSError):
            pass
        finally:
            self.sock.setblocking(True)

    def command(self, cmd, first=3.0, quiet=0.4, tries=1):
        """Sends an rcon command and returns its printed output, '' when the
        server didn't answer `tries` times. The output comes in one packet
        per 1 KB, the last one followed by `quiet` seconds of silence."""
        for _ in range(tries):
            reply = self._command(cmd, first, quiet)
            if reply:
                return reply
        return ''

    def _command(self, cmd, first, quiet):
        # SV_ConnectionlessPacket drops what comes faster than a packet a
        # second from an address, after a burst of 10
        wait = self.last_send + RCON_INTERVAL - time.time()
        if wait > 0:
            time.sleep(wait)
        self._drain()
        packet = OOB + ('rcon %s %s\n' % (self.password, cmd)).encode('latin-1')
        self.sock.sendto(packet, self.addr)
        self.last_send = time.time()
        chunks = []
        deadline = time.time() + first
        while True:
            left = deadline - time.time()
            if left <= 0:
                break
            self.sock.settimeout(left)
            try:
                data, _ = self.sock.recvfrom(65536)
            except socket.timeout:
                break
            except (socket.error, OSError):
                # Windows reports an ICMP port unreachable as an error on the next read
                time.sleep(0.2)
                continue
            if data.startswith(OOB + b'print\n'):
                chunks.append(data[len(OOB) + 6:].decode('latin-1'))
                deadline = time.time() + quiet
        # every line the server prints gets a color code in the redirect
        return re.sub(r'\^[0-9a-zA-Z]', '', ''.join(chunks))


# --------------------------------------------------------------------------
# serverstats output
# --------------------------------------------------------------------------

def parse_serverstats(text):
    """The numbers of a serverstats output (sv_main_stats.h), or None."""
    m = re.search(r'Server frames, last ([\d.]+) s: (\d+) frames at sv_fps (\d+) \(([\d.]+) ms budget\), '
                  r'(\d+) humans, (\d+) bots', text)
    if not m:
        return None
    s = {
        'span_s': float(m.group(1)), 'frames': int(m.group(2)), 'sv_fps_seen': int(m.group(3)),
        'budget_ms': float(m.group(4)), 'humans': int(m.group(5)), 'bots': int(m.group(6)),
    }
    for stage in STAGES:
        m = re.search(r'^%s\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s*$' % stage, text, re.M)
        if not m:
            return None
        for key, val in zip(('avg', 'p50', 'p95', 'p99', 'max'), m.groups()):
            s['%s_%s_ms' % (stage, key)] = float(val)
    patterns = (
        (r'load ([\d.]+) percent, p99 frame at ([\d.]+) percent of the budget, (\d+) frames over budget',
         ('load_pct', 'p99_pct_budget', 'over_budget')),
        (r'catch-up frames \(several game frames at once\): (\d+), most game frames in one: (\d+)',
         ('catchup_frames', 'max_game_frames')),
        (r'snapshots out: (\d+) \(([\d.]+)/s, ([\d.]+) KB/s\), ([\d.]+) entities each',
         ('snapshots', 'snapshots_per_s', 'snapshot_kb_per_s', 'entities_per_snapshot')),
        (r'full snapshots: (\d+) \((\d+) after a lost delta base\)', ('full_snapshots', 'fallback_snapshots')),
    )
    for pattern, keys in patterns:
        m = re.search(pattern, text)
        if not m:
            return None
        for key, val in zip(keys, m.groups()):
            s[key] = float(val) if '.' in val else int(val)
    m = re.search(r'frames while hibernating: (\d+)', text)
    s['hibernating'] = int(m.group(1)) if m else 0
    return s


def disturbed(stats, measure, fps, busy):
    """Why a step's numbers are not those of the server alone, or ''. A
    frame that waited (a stall: disk, other processes) is followed by a
    catch-up frame that runs the game frames it missed, so the step has
    fewer frames than it should: past 1 % of them (0.3 s in 30 s), the
    stalls weigh on the average and the maximum. A machine whose CPUs are
    all busy runs the server's frames slower (shared cores, lower clock)."""
    why = []
    expected = measure * fps
    if stats['frames'] < FRAMES_KEPT * expected:
        why.append('%d of %d frames, %d catch-up' % (stats['frames'], expected, stats['catchup_frames']))
    if busy is not None and busy >= MACHINE_BUSY:
        why.append('machine %.0f%% busy' % busy)
    return ', '.join(why)


# --------------------------------------------------------------------------
# one run
# --------------------------------------------------------------------------

def check_path(path, what):
    # the engine splits its command line at every '+', and '//' starts a
    # comment in its tokenizer
    if '+' in path or '//' in path.replace('\\', '/') or '"' in path or ';' in path:
        die('%s can\'t hold "+", "//", \'"\' or ";": %s' % (what, path))


def start_server(cmd, cwd, priority):
    # Its console output is in qconsole.log: written to a file, every line
    # would be a write that can hold the frame up.
    if os.name == 'nt':
        # Its own console, hidden: no window on the desktop. The standard
        # handles stay the console's: older servers crash drawing the input
        # line when their console's output goes elsewhere.
        si = subprocess.STARTUPINFO()
        si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        si.wShowWindow = 0      # SW_HIDE
        kwargs = {'startupinfo': si,
                  'creationflags': CREATE_NEW_CONSOLE | (ABOVE_NORMAL_PRIORITY_CLASS if priority == 'above' else 0)}
    else:
        kwargs = {'stdin': subprocess.DEVNULL, 'stdout': subprocess.DEVNULL, 'stderr': subprocess.DEVNULL}
    try:
        proc = subprocess.Popen(cmd, cwd=cwd, **kwargs)
    except OSError as e:
        die('can\'t start %s: %s' % (cmd[0], e))
    if priority == 'above' and os.name != 'nt':
        try:
            os.setpriority(os.PRIO_PROCESS, proc.pid, -5)
        except (AttributeError, OSError) as e:
            print('   warning: the server runs at normal priority (%s)' % e)
    return proc


def stop_server(proc, rcon):
    if proc.poll() is None:
        rcon.command('quit', first=1.0, quiet=0.2)
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()


def wait_until_running(proc, rcon, timeout):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if proc.poll() is not None:
            return 'the server exited (code %s)' % proc.returncode
        reply = rcon.command('serverstats 1', first=1.0, quiet=0.2)
        if 'Server frames' in reply or 'No server frame' in reply:
            return None
        if 'Bad rconpassword' in reply or 'No rconpassword' in reply:
            return 'rcon refused: %s' % reply.strip()
    return 'no answer from the server within %d s' % timeout


def bots_in_game(rcon):
    m = re.search(r'(\d+) humans, (\d+) bots', rcon.command('serverstats 1', tries=3))
    return int(m.group(2)) if m else None


def add_bots(args, rcon, home, fps, added, step):
    """Has the server add the bots of a step from a file, ADD_WAIT frames
    apart, and waits until they are in. Returns the bots in the game."""
    name = 'svramp_bots_%02d.cfg' % step
    with open(os.path.join(home, 'base', name), 'w') as f:
        for i in range(added, step):
            f.write('addbot %s %d\nwait %d\n' % (args.bots[i % len(args.bots)], args.skill, ADD_WAIT))
    rcon.command('exec %s' % name, tries=3)
    time.sleep(1.0 + (step - added) * ADD_WAIT / float(fps))
    deadline = time.time() + 30
    while True:
        bots = bots_in_game(rcon)
        if bots is None or bots >= step or time.time() > deadline:
            return bots


def run_once(args, run_name, map_name, fps, bench, rep, writer, csv_file):
    run_dir = os.path.join(args.out, run_name)
    home = os.path.join(run_dir, 'home')
    os.makedirs(os.path.join(home, 'base'))

    password = binascii.hexlify(os.urandom(8)).decode('ascii')
    sets = [
        ('sv_maxclients', '32'), ('sv_hostname', 'svramp'), ('g_gametype', '0'), ('fraglimit', '0'),
        ('timelimit', '0'), ('sv_hibernateFps', '0'), ('sv_statsLog', str(args.statslog)),
        ('sv_fps', str(fps)), ('sv_benchBotSnapshots', str(bench)), ('rconpassword', password),
    ] + [(n, v) for n, v in args.set]
    with open(os.path.join(home, 'base', 'svramp.cfg'), 'w') as f:
        for name, value in sets:
            f.write('set %s "%s"\n' % (name, value))

    cmd = [args.ded, '+set', 'dedicated', '1', '+set', 'ttycon', '0', '+set', 'logfile', '1',
           '+set', 'net_ip', args.ip, '+set', 'net_port', str(args.port), '+set', 'fs_basepath', args.basepath,
           '+set', 'fs_homepath', home, '+exec', 'svramp.cfg', '+map', map_name]
    if len(' '.join(cmd[1:])) + 16 > 1023:
        die('the command line is too long for the engine (1023 characters): use shorter paths')

    print('\n== %s: %s, sv_fps %d, sv_benchBotSnapshots %d%s' % (
        run_name, map_name, fps, bench, ''.join(' %s %s' % kv for kv in args.set)))
    sys.stdout.flush()

    proc = start_server(cmd, os.path.dirname(args.ded), args.priority)
    rcon = Rcon(args.ip, args.port, password)
    rows = []
    errors = []
    try:
        err = wait_until_running(proc, rcon, args.timeout)
        if err:
            errors.append(err)
            return rows, errors

        cvar = rcon.command('sv_benchBotSnapshots', first=1.0, quiet=0.2, tries=3)
        # an answer without a value: the cvar doesn't exist (no answer: the server was busy)
        if bench and cvar and 'is:' not in cvar:
            print('   warning: this jk2mvded has no sv_benchBotSnapshots, the bots\' snapshots are not encoded')

        added = 0
        for step in args.steps:
            if step > added:
                bots = add_bots(args, rcon, home, fps, added, step)
                added = step
                if bots is not None and bots < step:
                    errors.append('only %d bots joined at the %d bot step' % (bots, step))
            time.sleep(args.settle)
            tries = 0
            while True:
                tries += 1
                cpu_start = cpu_times()
                start_time = time.time()
                time.sleep(args.measure)
                cpu_end = cpu_times()
                reply = rcon.command('serverstats %d' % args.measure, tries=3)
                end_time = time.time()
                stats = parse_serverstats(reply)
                busy = cpu_busy_percent(cpu_start, cpu_end)
                if stats:
                    why = disturbed(stats, args.measure, fps, busy)
                elif 'No server frame' in reply:
                    why = 'a stall as long as the measure'
                else:
                    why = ''
                if not why or tries > args.retries:
                    break
                # kept aside: the next measure takes its place
                with open(os.path.join(run_dir, 'serverstats_%02dbots_try%d.txt' % (step, tries)), 'w') as f:
                    f.write(reply)
                print('  %4d  disturbed (%s): measuring again' % (step, why))
                sys.stdout.flush()
            with open(os.path.join(run_dir, 'serverstats_%02dbots.txt' % step), 'w') as f:
                f.write(reply)
            if stats is None:
                if proc.poll() is not None:
                    errors.append('the server exited during the %d bot step (code %s)' % (step, proc.returncode))
                    break
                errors.append('no serverstats output at %d bots: %r' % (step, reply[:200]))
                continue
            if stats['bots'] != step:
                errors.append('%d bots in the game at the %d bot step' % (stats['bots'], step))
            if stats['sv_fps_seen'] != fps:
                errors.append('the server runs at sv_fps %d, not %d' % (stats['sv_fps_seen'], fps))
            row = {
                'run': run_name, 'map': map_name, 'sv_fps': fps, 'bench': bench, 'rep': rep, 'step': step,
                'settings': ' '.join('%s=%s' % kv for kv in args.set),
                'machine_cpu_pct': '' if busy is None else round(busy, 1),
                'disturbed': why, 'tries': tries,
                'start_time': int(start_time), 'end_time': int(end_time + 1),
            }
            row.update(stats)
            rows.append(row)
            writer.writerow(row)
            csv_file.flush()
            print_step(row, header=len(rows) == 1)
    finally:
        stop_server(proc, rcon)
        rcon.close()

    log_path = os.path.join(home, 'base', 'qconsole.log')
    try:
        with open(log_path, 'rb') as f:
            log = f.read().decode('latin-1').replace('\r\n', '\n')
    except (IOError, OSError):
        log = ''
        errors.append('no qconsole.log in %s' % os.path.dirname(log_path))
    for marker in FATAL_MARKERS:
        if marker in log:
            errors.append('the log has %r (%s)' % (marker.replace('\n', ' '), log_path))
    return rows, errors


def step_seconds(args, run_name, rows, seconds):
    """Adds the sv_statsLog lines of the run (a line a second, stamped with
    the server's clock when written) that fall in each step's measure to
    seconds, the CSV of all runs, with the run and the step in front."""
    try:
        with open(os.path.join(args.out, run_name, 'home', 'svstats.csv'), newline='') as f:
            lines = list(csv.reader(f))
    except (IOError, OSError):
        return
    if len(lines) < 2 or lines[0][0] != 'time':
        return
    if seconds['writer'] is None:
        seconds['writer'] = csv.writer(seconds['file'])
        seconds['writer'].writerow(['run', 'step'] + lines[0])
    for line in lines[1:]:
        try:
            stamp = int(line[0])
        except (ValueError, IndexError):
            continue
        for row in rows:
            # a line covers the second before its stamp
            if row['start_time'] < stamp <= row['end_time']:
                seconds['writer'].writerow([run_name, row['step']] + line)
                break
    seconds['file'].flush()


# --------------------------------------------------------------------------
# report
# --------------------------------------------------------------------------

def fmt(v, digits=2):
    return ('%%.%df' % digits) % v


def print_step(row, header=False, out=None):
    lines = []
    if header:
        lines.append('  bots   avg ms  p50 ms  p99 ms  p99/budget  max ms  over catchup  botai  game  snap ms'
                     '  snaps/s   KB/s  machine')
    snap = row['snapbuild_avg_ms'] + row['snapsend_avg_ms']
    lines.append('  %4d  %7s %7s %7s     %5.0f%%  %6s  %4d %7d %6s %5s %8s %8.0f %6.0f  %4s %s' % (
        row['step'], fmt(row['total_avg_ms']), fmt(row['total_p50_ms']), fmt(row['total_p99_ms']),
        row['p99_pct_budget'], fmt(row['total_max_ms'], 1), row['over_budget'], row['catchup_frames'],
        fmt(row['botai_avg_ms']), fmt(row['game_avg_ms']), fmt(snap), row['snapshots_per_s'],
        row['snapshot_kb_per_s'], '' if row['machine_cpu_pct'] == '' else '%3.0f%%' % row['machine_cpu_pct'],
        '! ' + row['disturbed'] if row['disturbed'] else ''))
    text = '\n'.join(lines)
    if out is None:
        print(text)
        sys.stdout.flush()
    return text


def crossings(rows):
    """Where the p99 frame time crosses each threshold, interpolated between
    the steps around it."""
    if not rows:
        return []
    budget = rows[0]['budget_ms']
    text = []
    under = []
    for pct in THRESHOLDS:
        limit = budget * pct / 100.0
        prev = None
        for row in rows:
            if row['total_p99_ms'] >= limit:
                if prev is None:
                    text.append('p99 is past %d%% of the budget (%.1f ms) from the first step, %d bots' % (
                        pct, limit, row['step']))
                else:
                    span = row['total_p99_ms'] - prev['total_p99_ms']
                    at = prev['step'] + (limit - prev['total_p99_ms']) * (row['step'] - prev['step']) / span
                    text.append('p99 crosses %d%% of the budget (%.1f ms) between %d and %d bots (about %.0f)' % (
                        pct, limit, prev['step'], row['step'], at))
                break
            prev = row
        else:
            under.append('%d%%' % pct)
    last = rows[-1]
    if under:
        text.append('p99 stays under %s of the budget up to %d bots: %.2f ms, %.0f%% of %.1f ms' % (
            ' and '.join(under), last['step'], last['total_p99_ms'], last['p99_pct_budget'], budget))
    if any(row['disturbed'] for row in rows):
        text.append('steps marked ! were still disturbed after the retries (stalls, busy machine)')
    return text


def main():
    parser = argparse.ArgumentParser(usage='%(prog)s <jk2mvded> [options]', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('ded', help='the jk2mvded executable')
    parser.add_argument('--basepath', help='fs_basepath (default: the folder of jk2mvded)')
    parser.add_argument('--out', help='results folder (default: svramp-<date>-<time>)')
    parser.add_argument('--maps', type=name_list, default=['ffa_bespin'])
    parser.add_argument('--fps', type=int_list, default=[20])
    parser.add_argument('--bench', type=int_list, default=[1])
    parser.add_argument('--steps', type=int_list, default=[0, 8, 16, 24, 31])
    parser.add_argument('--settle', type=float, default=10.0)
    parser.add_argument('--measure', type=int, default=30)
    parser.add_argument('--runs', type=int, default=1)
    parser.add_argument('--set', nargs=2, action='append', default=[], metavar=('NAME', 'VALUE'))
    parser.add_argument('--skill', type=int, default=4)
    parser.add_argument('--bots', type=name_list, default=list(RETAIL_BOTS))
    parser.add_argument('--statslog', type=int, choices=(0, 1), default=1)
    parser.add_argument('--retries', type=int, default=2)
    parser.add_argument('--priority', choices=('normal', 'above'), default='normal')
    parser.add_argument('--port', type=int, default=29070)
    parser.add_argument('--ip', default='127.0.0.1')
    parser.add_argument('--timeout', type=int, default=120)
    args = parser.parse_args()
    args.set = [tuple(kv) for kv in args.set]      # pairs, for the % formatting

    args.ded = os.path.abspath(args.ded)
    if not os.path.isfile(args.ded):
        die('no such file: %s' % args.ded)
    args.basepath = os.path.abspath(args.basepath or os.path.dirname(args.ded))
    args.out = os.path.abspath(args.out or datetime.datetime.now().strftime('svramp-%Y%m%d-%H%M%S'))
    for path, what in ((args.ded, 'the jk2mvded path'), (args.basepath, '--basepath'), (args.out, '--out')):
        check_path(path, what)
    if not args.maps or not args.fps or not args.bench or not args.bots or not args.steps:
        die('--maps, --fps, --bench, --bots and --steps can\'t be empty')
    if args.steps != sorted(set(args.steps)) or args.steps[0] < 0:
        die('--steps must be increasing bot counts')
    if any(f < 1 or f > 1000 for f in args.fps):
        die('--fps values go from 1 to 1000')
    if args.measure < 1 or args.settle < 0 or args.runs < 1 or args.retries < 0 or not 1 <= args.skill <= 5:
        die('--measure, --runs, --retries and --skill (1-5) must be positive')
    if args.measure * max(args.fps) > 8000:
        die('serverstats keeps the last 8192 frames: --measure x sv_fps must stay under 8000')
    for name, value in args.set:
        if not re.match(r'^[A-Za-z0-9_]+$', name) or re.search(r'["\n\r;]', value):
            die('--set takes a cvar name and a value without quotes or ";": %s %s' % (name, value))
        if name.lower() in ('sv_fps', 'sv_benchbotsnapshots', 'sv_statslog', 'rconpassword', 'logfile'):
            die('%s is set by svramp (--fps, --bench, --statslog)' % name)
    if os.path.exists(args.out) and os.listdir(args.out):
        die('%s is not empty' % args.out)
    os.makedirs(args.out, exist_ok=True)

    columns = ['run', 'map', 'sv_fps', 'bench', 'rep', 'step', 'settings', 'humans', 'bots', 'frames', 'span_s',
               'budget_ms']
    columns += ['total_%s_ms' % k for k in ('avg', 'p50', 'p95', 'p99', 'max')]
    columns += ['p99_pct_budget', 'load_pct', 'over_budget', 'catchup_frames', 'max_game_frames', 'hibernating']
    for stage in STAGES[:-1]:
        columns += ['%s_avg_ms' % stage, '%s_p99_ms' % stage]
    columns += ['snapshots', 'snapshots_per_s', 'snapshot_kb_per_s', 'entities_per_snapshot', 'full_snapshots',
                'fallback_snapshots', 'machine_cpu_pct', 'disturbed', 'tries', 'start_time', 'end_time']

    results = []
    failed = False
    with open(os.path.join(args.out, 'steps.csv'), 'w', newline='') as csv_file, \
            open(os.path.join(args.out, 'seconds.csv'), 'w', newline='') as seconds_file:
        writer = csv.DictWriter(csv_file, fieldnames=columns, extrasaction='ignore')
        writer.writeheader()
        seconds = {'file': seconds_file, 'writer': None}
        for map_name in args.maps:
            for fps in args.fps:
                for bench in args.bench:
                    for rep in range(1, args.runs + 1):
                        run_name = '%s_fps%d_bench%d_%d' % (map_name, fps, bench, rep)
                        rows, errors = run_once(args, run_name, map_name, fps, bench, rep, writer, csv_file)
                        step_seconds(args, run_name, rows, seconds)
                        for e in errors:
                            print('   ERROR: %s' % e)
                        failed = failed or bool(errors)
                        results.append((run_name, map_name, fps, bench, rows))
                        for line in crossings(rows):
                            print('   ' + line)
    if seconds['writer'] is None:
        os.remove(os.path.join(args.out, 'seconds.csv'))

    report = []
    for run_name, map_name, fps, bench, rows in results:
        report.append('%s: %s, sv_fps %d (%.1f ms budget), sv_benchBotSnapshots %d%s' % (
            run_name, map_name, fps, 1000.0 / fps, bench, ''.join(' %s %s' % kv for kv in args.set)))
        for i, row in enumerate(rows):
            report.append(print_step(row, header=i == 0, out=True))
        report += ['  ' + line for line in crossings(rows)]
        report.append('')
    with open(os.path.join(args.out, 'report.txt'), 'w') as f:
        f.write('\n'.join(report) + '\n')
    print('\nsteps: %s\nreport: %s' % (os.path.join(args.out, 'steps.csv'), os.path.join(args.out, 'report.txt')))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
