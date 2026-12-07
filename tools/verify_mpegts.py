"""Inspect an actual MPEG-TS capture without changing the live sender."""
import argparse
import json
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('path')
args = parser.parse_args()
raw = Path(args.path).read_bytes()
# A timed TCP read can end partway through the final TS packet.
trailing_bytes = len(raw) % 188
if trailing_bytes:
    raw = raw[:-trailing_bytes]

def crc32_mpeg(data):
    crc = 0xffffffff
    for byte in data:
        crc ^= byte << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return crc

def read_pts(data):
    assert all(data[i] & 1 for i in (0, 2, 4)), 'Missing PTS marker'
    return (((data[0] >> 1) & 7) << 30) | (data[1] << 22) | \
        ((data[2] >> 1) << 15) | (data[3] << 7) | (data[4] >> 1)

tables = {0: [], 0x100: []}
continuity = {}
pts, pcr, frames = [], [], []
active = None
for index in range(0, len(raw), 188):
    packet = raw[index:index + 188]
    assert packet[0] == 0x47 and not packet[1] & 0x80, 'TS sync/error indicator'
    pid = ((packet[1] & 31) << 8) | packet[2]
    cc, adaptation = packet[3] & 15, (packet[3] >> 4) & 3
    if adaptation & 1:
        if pid in continuity:
            assert cc == (continuity[pid] + 1) % 16, f'Continuity gap PID {pid}'
        continuity[pid] = cc
    start = 4
    if adaptation & 2:
        length = packet[4]
        if length and packet[5] & 0x10:
            value = (packet[6] << 25) | (packet[7] << 17) | (packet[8] << 9) | \
                (packet[9] << 1) | (packet[10] >> 7)
            pcr.append(value)
        start += length + 1
    if not adaptation & 1:
        continue
    payload = packet[start:]
    if pid in tables:
        assert packet[1] & 0x40, 'Unexpected table continuation'
        section = payload[1 + payload[0]:]
        size = 3 + (((section[1] & 15) << 8) | section[2])
        assert crc32_mpeg(section[:size]) == 0, 'PAT/PMT CRC mismatch'
        tables[pid].append(index // 188)
    elif pid == 0x101:
        if packet[1] & 0x40:
            assert payload[:4] == bytes.fromhex('000001e0'), 'Missing video PES header'
            assert payload[7] & 0x80, 'Missing PES PTS'
            pts.append(read_pts(payload[9:14]))
            active = {'ts_index': index // 188, 'data': bytearray()}
            frames.append(active)
            payload = payload[9 + payload[8]:]
        assert active is not None, 'Capture begins in middle of PES'
        active['data'].extend(payload)

idr_count = 0
for frame in frames:
    data = bytes(frame['data'])
    import re
    nals = [match[1][0] & 31 for match in re.findall(rb'(\x00\x00(?:\x00)?\x01)(.)', data)]
    if 5 in nals:
        idr_count += 1
        assert 7 in nals and 8 in nals, 'IDR missing SPS/PPS'
        assert frame['ts_index'] - 2 in tables[0], 'IDR missing preceding PAT'
        assert frame['ts_index'] - 1 in tables[0x100], 'IDR missing preceding PMT'

assert len(pts) == len(pcr) and len(pts) > 1
assert all(b > a for a, b in zip(pts, pts[1:])), 'PTS not increasing'
assert all(b > a for a, b in zip(pcr, pcr[1:])), 'PCR not increasing'
assert all((p - c) % (1 << 33) == 9000 for p, c in zip(pts, pcr)), 'Unexpected PTS/PCR lead'
print(json.dumps({
    'ts_packets': len(raw) // 188, 'pes_frames': len(pts), 'idr': idr_count,
    'trailing_capture_bytes_ignored': trailing_bytes,
    'pat': len(tables[0]), 'pmt': len(tables[0x100]), 'crc_and_continuity': 'PASS',
    'pts_and_pcr_monotonic': True, 'pts_pcr_lead_ms': 100,
    'fps_from_pts': (len(pts) - 1) * 90000 / (pts[-1] - pts[0]),
}, indent=2))
