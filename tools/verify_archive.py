#!/usr/bin/env python3
"""Check archived payloads and recorded captures without touching hardware."""
import ast
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def main():
    manifest = ROOT / 'MANIFEST.sha256'
    entries = {}
    for line in manifest.read_text(encoding='utf-8').splitlines():
        digest, name = line.split('  ', 1)
        path = ROOT / name
        assert path.is_file(), name
        assert hashlib.sha256(path.read_bytes()).hexdigest() == digest, name
        entries[name] = digest
    payloads = {p.relative_to(ROOT).as_posix() for p in ROOT.rglob('*')
                if p.is_file() and '.git' not in p.relative_to(ROOT).parts
                and '__pycache__' not in p.parts and p.suffix != '.pyc'
                and p.name != 'MANIFEST.sha256'}
    assert set(entries) == payloads, 'Unlisted or missing payload'
    for path in ROOT.rglob('*.py'):
        ast.parse(path.read_text(encoding='utf-8'), filename=str(path))
    for path in ROOT.rglob('*.json'):
        if '.git' not in path.relative_to(ROOT).parts:
            json.loads(path.read_text(encoding='utf-8'))
    assert entries['driver/ar0234.c'] == (
        'a2fbec0b4b50abebb9cd93ac10b16f2b1f14d828707be85cdf2479dff552f7b0')
    patch = (ROOT / 'patches/applied/0001-rk3576-ar0234-integration.patch').read_text()
    header = '+++ b/kernel-6.1/drivers/media/i2c/ar0234.c\n'
    section = patch.split(header, 1)[1].split('\ndiff --git ', 1)[0]
    added = ''.join(line[1:] + '\n' for line in section.splitlines()
                    if line.startswith('+'))
    assert added.encode('utf-8') == (ROOT / 'driver/ar0234.c').read_bytes()
    evidence = ROOT / 'validation/2026-12-06/reboot-validation'
    summary = json.loads((evidence / 'summary.json').read_text())
    assert len(summary) == 3 and len({s['boot_id'] for s in summary}) == 3
    for entry in summary:
        n = str(entry['reboot'])
        capture = (evidence / (n + '.capture')).read_text()
        seq = [int(x) for x in re.findall(r'seq:\s*(\d+)', capture)]
        assert seq == list(range(600)), n
        before = (evidence / (n + '.before')).read_text().splitlines()
        after = (evidence / (n + '.after')).read_text().splitlines()
        assert after[:len(before)] == before
        new = after[len(before):]
        assert sum('MIPI_CSI2 ERR2:0x30000' in s for s in new) == 1
        assert not any(re.search(r'ERR1|size err|Page fault|recovery', s) for s in new)
        assert entry['gaps'] == 0 and len(entry['err2']) == 1
    print('PASS: %d manifest entries, Python/JSON syntax, final driver hash, '
          '3 independent 600-frame captures; ERR2 remains in all 3.' % len(entries))


if __name__ == '__main__':
    main()
