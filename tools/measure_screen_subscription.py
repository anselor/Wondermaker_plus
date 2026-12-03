#!/usr/bin/env python3
"""Measure one idle interval for existing native-screen Moonraker connections."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import socket
import struct
import time


def cpu_ticks(pid):
    # comm may contain spaces or parentheses. The suffix begins at field 3.
    fields = Path('/proc', str(pid), 'stat').read_text().rsplit(')', 1)[1].split()
    return int(fields[19]), int(fields[11]) + int(fields[12])


def connections(pid, server_port=7125):
    inodes = set()
    for fd in Path('/proc', str(pid), 'fd').iterdir():
        try:
            target = os.readlink(fd)
        except FileNotFoundError:
            continue
        if target.startswith('socket:['):
            inodes.add(target[8:-1])
    result = {}
    for line in Path('/proc', str(pid), 'net/tcp').read_text().splitlines()[1:]:
        row = line.split()
        address, port = row[1].split(':')
        if (row[3] == '01' and row[9] in inodes and address == '0100007F'
                and row[2] == '0100007F:%04X' % server_port):
            result[int(port, 16)] = row[9]
    return result


class Connection:
    def __init__(self, field_sizes=False):
        self.field_sizes = field_sizes
        self.member_bytes = {}
        self.sent = self.received = self.undecoded = 0
        self.buffer = bytearray()
        self.next_seq = None
        self.methods = Counter()
        self.method_bytes = Counter()
        self.changed_fields = Counter()
        self.wm = self.stock = False

    def server_data(self, seq, data):
        self.received += len(data)
        if self.next_seq is not None and self.next_seq != seq:
            self.buffer.clear()
            self.undecoded += 1
        self.next_seq = (seq + len(data)) % (1 << 32)
        self.buffer.extend(data)
        while len(self.buffer) >= 2:
            first, length = self.buffer[:2]
            if first not in (0x81, 0x88, 0x89, 0x8a) or length & 128:
                self.buffer.clear()
                self.undecoded += 1
                return
            offset = 2
            if length >= 126:
                n = 2 if length == 126 else 8
                if len(self.buffer) < offset + n:
                    return
                length = int.from_bytes(self.buffer[offset:offset+n], 'big')
                offset += n
            if length > 262144:
                self.buffer.clear()
                self.undecoded += 1
                return
            if len(self.buffer) < offset + length:
                return
            payload = self.buffer[offset:offset+length]
            del self.buffer[:offset+length]
            if first != 0x81:
                continue
            try:
                msg = json.loads(payload)
            except (ValueError, UnicodeError):
                self.undecoded += 1
                continue
            if not isinstance(msg, dict):
                continue
            method = msg.get('method')
            if not isinstance(method, str):
                continue
            self.methods[method] += 1
            self.method_bytes[method] += offset + length
            params = msg.get('params')
            if not isinstance(params, list) or not params or not isinstance(params[0], dict):
                continue
            change = params[0]
            if self.field_sizes:
                if method == 'notify_status_update':
                    for obj, fields in change.items():
                        if isinstance(fields, dict):
                            self._measure_members(method, fields, obj + '.')
                elif method == 'notify_proc_stat_update':
                    self._measure_members(method, change)
            if method != 'notify_status_update':
                continue
            for obj, fields in change.items():
                if isinstance(fields, dict):
                    self.changed_fields.update(obj + '.' + field for field in fields)
            self.wm |= 'wmp_screen' in change
            self.stock |= ('custom_hall' in change or 'heater_bed' in change
                           or 'estimated_print_time' in (change.get('toolhead') or {}))

    def _measure_members(self, method, fields, prefix=''):
        sizes = self.member_bytes.setdefault(method, Counter())
        for key, value in fields.items():
            # Count compact UTF-8 key:value bytes, excluding the enclosing braces.
            encoded = json.dumps({key: value}, ensure_ascii=False, separators=(',', ':'))
            sizes[prefix + key] += len(encoded.encode('utf-8')) - 2

    def report(self, elapsed):
        role = ('ambiguous' if self.wm and self.stock else 'WM+' if self.wm
                else 'stock signature' if self.stock else 'unclassified')
        result = dict(role=role, server_bytes=self.received, client_bytes=self.sent,
                    server_Bps=round(self.received/elapsed, 1),
                    methods=dict(self.methods), method_frame_bytes=dict(self.method_bytes),
                    changed_fields=dict(self.changed_fields), decode_gaps=self.undecoded,
                    unfinished_frame_bytes=len(self.buffer))
        if self.field_sizes:
            result['estimated_member_json_bytes'] = self.member_bytes
        return result


def run(screen, processes, seconds, field_sizes=False):
    before = connections(screen)
    streams = {port: Connection(field_sizes) for port in before}
    with socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x800)) as capture:
        capture.bind(('lo', 0))
        ticks = {name: cpu_ticks(pid) for name, pid in processes.items()}
        start = time.monotonic()
        end = start + seconds
        while True:
            remaining = end - time.monotonic()
            if remaining <= 0:
                break
            capture.settimeout(remaining)
            try:
                packet, addr = capture.recvfrom(131072)
            except socket.timeout:
                break
            if (addr[2] == socket.PACKET_OUTGOING or len(packet) < 54 or packet[23] != 6
                    or packet[26:34] != b'\x7f\0\0\1' * 2):
                continue
            tcp = 14 + (packet[14] & 15) * 4
            if tcp+20 > len(packet):
                continue
            src, dst, seq = struct.unpack_from('!HHI', packet, tcp)
            if not (src == 7125 and dst in streams or dst == 7125 and src in streams):
                continue
            data = packet[tcp + (packet[tcp+12] >> 4) * 4:14+int.from_bytes(packet[16:18], 'big')]
            if data:
                if src == 7125:
                    streams[dst].server_data(seq, data)
                else:
                    streams[src].sent += len(data)
        elapsed = time.monotonic() - start
    hz = os.sysconf('SC_CLK_TCK')
    cpu = {}
    for name, pid in processes.items():
        ident, last = cpu_ticks(pid)
        if ident != ticks[name][0]:
            raise RuntimeError(name + ' restarted during measurement')
        cpu[name] = round((last-ticks[name][1])*100/(elapsed*hz), 2)
    after = connections(screen)
    streams_report = {port: stream.report(elapsed) for port, stream in streams.items()
                      if after.get(port) == before[port]}
    roles = Counter(stream['role'] for stream in streams_report.values())
    return dict(seconds=elapsed, cpu_pct_one_core=cpu, persistent_ports_stable=before==after,
                wm_stream_identified=(before == after and roles['WM+'] == 1
                                      and roles['ambiguous'] == 0), streams=streams_report)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('screen', 'klipper', 'moonraker'):
        parser.add_argument('--'+name, type=int, required=True, metavar='PID')
    parser.add_argument('--seconds', type=int, default=30)
    parser.add_argument('--field-sizes', action='store_true',
                        help='estimate compact JSON bytes per status field and process statistics group')
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error('duration must be positive')
    print(json.dumps(run(args.screen, {k: getattr(args, k) for k in
        ('screen', 'klipper', 'moonraker')}, args.seconds, args.field_sizes), indent=2))
