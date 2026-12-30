#!/usr/bin/env python3
"""When the server's packets leave: a UDP relay between one client and a
server that stamps every packet and reports how fast large messages arrive.

A message of 1300 bytes or more (the gamestate sent on connect and map
change, a big snapshot, download blocks) leaves in fragments of up to 1300
bytes, all with the message's sequence number and the fragment bit set. The
relay reads only that header, which is not encoded, so it works with any
server and client of the 1.02 to 1.04 protocols.

Start the server, then the relay, then connect the client to the relay
(`connect 127.0.0.1:<listen port>`). Stop the relay with Ctrl+C or
--seconds. A server takes a client on loopback or a LAN for a local one: it
sends it a snapshot every frame and counts its rate as 99999. Start the
server with `+set net_forcenonlocal 1` so that it paces the client as over
the internet, and the client too, so that it sends its packets at
cl_maxpackets instead of every frame.

It prints the gamestate (the largest message of the 3 s after the server's
connectResponse) and, once the client is in the game, the messages per
second, how long the fragmented ones took from their first to their last
fragment (each one of 4000 bytes or more on its own line, as the gamestate
of a map change) and the time between whole messages. --log writes one
line per packet (time in ns, direction: 0 client to server, 1 server to
client, length, and what the header says), which --replay reports on later.

usage: netchan_timing.py [--listen 127.0.0.1:27961] --server <host:port> [--seconds N] [--log file]
       netchan_timing.py --replay <file>

Python 3, standard library only. Not part of ctest.
"""

import argparse
import socket
import struct
import sys
import threading
import time

FRAGMENT_SIZE = 1300        # FRAGMENT_SIZE of net_chan.cpp
FRAGMENT_BIT = 0x80000000


def address(text):
    host, _, port = text.rpartition(':')
    return (host or '127.0.0.1', int(port))


class Relay:
    def __init__(self, listen, server):
        self.client_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.client_sock.bind(listen)
        self.server_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.server_sock.bind((listen[0], 0))
        for s in (self.client_sock, self.server_sock):
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
            s.settimeout(0.2)
        self.server = server
        self.client = None
        self.packets = []           # (ns, direction, first 24 bytes, length)
        self.lock = threading.Lock()
        self.stopping = False
        self.threads = [threading.Thread(target=self.pump, args=(self.client_sock, 0), daemon=True),
                        threading.Thread(target=self.pump, args=(self.server_sock, 1), daemon=True)]
        for t in self.threads:
            t.start()

    def pump(self, sock, direction):
        while not self.stopping:
            try:
                data, addr = sock.recvfrom(65536)
            except (socket.timeout, OSError):
                continue
            now = time.perf_counter_ns()
            with self.lock:
                self.packets.append((now, direction, data[:24], len(data)))
            if direction == 0:
                self.client = addr
                self.server_sock.sendto(data, self.server)
            elif self.client:
                self.client_sock.sendto(data, self.client)

    def stop(self):
        self.stopping = True
        for t in self.threads:
            t.join(1)


def server_messages(packets):
    """the server's netchan messages, with the times of their first and last
    packet, their size and fragment count, and the connectResponse times"""
    messages = []
    connects = []
    current = None
    for ns, direction, head, length in packets:
        if direction != 1 or length < 4:
            continue
        sequence = struct.unpack('<I', head[:4])[0]
        if sequence == 0xffffffff:
            if head[4:].startswith(b'connectResponse'):
                connects.append(ns)
            continue
        if not sequence & FRAGMENT_BIT:
            messages.append({'t0': ns, 't1': ns, 'size': length - 4, 'frags': 1, 'complete': True})
            current = None
            continue
        start, frag_len = struct.unpack('<HH', head[4:8])
        if current is None or current['seq'] != sequence or start == 0:
            current = {'t0': ns, 't1': ns, 'size': 0, 'frags': 0, 'seq': sequence, 'complete': False}
            messages.append(current)
        current['t1'] = ns
        current['size'] += frag_len
        current['frags'] += 1
        if frag_len < FRAGMENT_SIZE:
            current['complete'] = True
            current = None
    return messages, connects


def percentile(values, p):
    values = sorted(values)
    if not values:
        return float('nan')
    k = (len(values) - 1) * p / 100.0
    i = int(k)
    j = min(i + 1, len(values) - 1)
    return values[i] + (values[j] - values[i]) * (k - i)


def in_game_since(packets, after):
    """the start of the first second after 'after' in which the client sent
    20 packets or more: it sends one a second until it is in the game"""
    counts = {}
    for ns, direction, head, length in packets:
        if direction == 0 and ns > after:
            second = (ns - after) // 1000000000
            counts[second] = counts.get(second, 0) + 1
    for second in sorted(counts):
        if counts[second] >= 20:
            return after + second * 1000000000
    return None


def report(packets):
    messages, connects = server_messages(packets)
    if not messages:
        print('no message from the server')
        return
    start = messages[0]['t0']
    if connects:
        window = [m for m in messages if m['frags'] > 1 and connects[0] < m['t0'] <= connects[0] + 3e9]
        if window:
            gamestate = max(window, key=lambda m: m['size'])
            print('gamestate: %d bytes in %d fragments, %.1f ms from the first to the last%s'
                  % (gamestate['size'], gamestate['frags'], (gamestate['t1'] - gamestate['t0']) / 1e6,
                     '' if gamestate['complete'] else ' (incomplete)'))
            start = gamestate['t1']
    # in the game, a second later: the first snapshots come before the client
    # has loaded the map, a second apart
    start = in_game_since(packets, start)
    if start is None:
        return
    # until the client leaves: the server then sends a message a second
    end = max(ns for ns, direction, head, length in packets if direction == 0)
    later = [m for m in messages if start + 1e9 < m['t0'] <= end]
    if len(later) < 2:
        return
    span = (later[-1]['t1'] - later[0]['t0']) / 1e9
    fragmented = [m for m in later if m['frags'] > 1]
    print('in the game: %d messages in %.1f s, %.1f a second, %.0f bytes a second; %d fragmented'
          % (len(later), span, (len(later) - 1) / span if span > 0 else 0,
             sum(m['size'] for m in later) / span if span > 0 else 0, len(fragmented)))
    if fragmented:
        spreads = [(m['t1'] - m['t0']) / 1e6 for m in fragmented]
        print('fragmented: median %.0f bytes in %.0f fragments, first to last fragment: '
              'median %.1f ms, 95%% %.1f ms, most %.1f ms'
              % (percentile([m['size'] for m in fragmented], 50), percentile([m['frags'] for m in fragmented], 50),
                 percentile(spreads, 50), percentile(spreads, 95), max(spreads)))
        for m in fragmented:
            if m['size'] >= 4000:
                print('  large: %d bytes in %d fragments, %.1f ms' % (m['size'], m['frags'], (m['t1'] - m['t0']) / 1e6))
    ends = sorted(m['t1'] for m in later)
    gaps = [(b - a) / 1e6 for a, b in zip(ends, ends[1:])]
    print('time between whole messages: median %.1f ms, 95%% %.1f ms, 99%% %.1f ms, most %.1f ms'
          % (percentile(gaps, 50), percentile(gaps, 95), percentile(gaps, 99), max(gaps)))


def write_log(packets, path):
    """one line per packet: ns, direction, length, then 'oob <first word>',
    'msg <sequence>' or, for the server's fragments, 'frag <sequence> <start>
    <length>'"""
    with open(path, 'w') as f:
        for ns, direction, head, length in packets:
            line = '%d %d %d' % (ns, direction, length)
            if length >= 4:
                sequence = struct.unpack('<I', head[:4])[0]
                if sequence == 0xffffffff:
                    words = head[4:].split()
                    word = ''.join(chr(c) if 33 <= c < 127 else '?' for c in words[0]) if words else '-'
                    line += ' oob %s' % word
                elif direction == 1 and sequence & FRAGMENT_BIT and length >= 8:
                    start, frag_len = struct.unpack('<HH', head[4:8])
                    line += ' frag %d %d %d' % (sequence & ~FRAGMENT_BIT, start, frag_len)
                else:
                    line += ' msg %d' % (sequence & ~FRAGMENT_BIT)
            f.write(line + '\n')


def read_log(path):
    """the packets of a log written by write_log, with the headers it kept"""
    packets = []
    with open(path) as f:
        for line in f:
            fields = line.split()
            ns, direction, length = int(fields[0]), int(fields[1]), int(fields[2])
            head = b''
            if len(fields) >= 5 and fields[3] == 'oob':
                head = b'\xff\xff\xff\xff' + fields[4].encode('latin-1')
            elif len(fields) >= 7 and fields[3] == 'frag':
                head = struct.pack('<IHH', int(fields[4]) | FRAGMENT_BIT, int(fields[5]), int(fields[6]))
            elif len(fields) >= 5 and fields[3] == 'msg':
                head = struct.pack('<I', int(fields[4]))
            packets.append((ns, direction, head, length))
    return packets


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--listen', default='127.0.0.1:27961', type=address)
    parser.add_argument('--server', type=address)
    parser.add_argument('--seconds', type=float, default=0)
    parser.add_argument('--log', help='write the packets to this file')
    parser.add_argument('--replay', help='report on a file written by --log instead of relaying')
    args = parser.parse_args()

    if args.replay:
        report(read_log(args.replay))
        return 0
    if not args.server:
        parser.error('--server is needed to relay')

    relay = Relay(args.listen, args.server)
    print('relaying %s:%d to %s:%d' % (args.listen + args.server), flush=True)
    try:
        start = time.time()
        while not args.seconds or time.time() - start < args.seconds:
            time.sleep(0.2)
    except KeyboardInterrupt:
        pass
    relay.stop()
    packets = list(relay.packets)
    if args.log:
        write_log(packets, args.log)
    report(packets)
    return 0


if __name__ == '__main__':
    sys.exit(main())
