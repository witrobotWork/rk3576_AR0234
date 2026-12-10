#!/usr/bin/env python3
"""Read-only verification of the final AR0234 profile, including ISO-interpolated results."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import time

HERE = Path(__file__).resolve().parent

def select(value, keys):
    for key in keys:
        value = value[key]
    return value

def evaluate(rule, value, same):
    kind = rule.get('kind', 'same')
    if kind == 'near':
        return abs(float(value) - rule['expected']) <= rule['tolerance']
    if kind == 'subset':
        return isinstance(value, dict) and all(k in value and same(value[k], v)
                                              for k, v in rule['expected'].items())
    if kind == 'module':
        rows = value['module_ctl']
        row = next((x for x in rows if x['type'] == rule['module']), None)
        return row is not None and all(same(row.get(k), v) for k, v in rule['expected'].items())
    return same(value, rule['expected'])

def collect(expected, legacy, snapshot=None):
    paths = list(dict.fromkeys(x['path'] for x in expected['checks']))
    if snapshot is None:
        with legacy.Client() as client:
            data = {path: client.get(path) for path in paths}
    else:
        data = snapshot['results']
    checks = {}
    for rule in expected['checks']:
        try:
            value = select(data[rule['path']], rule.get('keys', []))
            checks[rule['name']] = evaluate(rule, value, legacy.same)
        except (KeyError, IndexError, TypeError, ValueError, StopIteration):
            checks[rule['name']] = False
    exposure = data['/uapi/0/ae_uapi/queryExpInfo']
    return {'profile_id': expected['profile_id'], 'checks': checks,
            'all_passed': all(checks.values()),
            'exposure': exposure['linExpInfo']['expParam'], 'fps': exposure['fps']}

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--timeout', type=float, default=40)
    parser.add_argument('--expected', default=str(HERE / 'expected-profile-final.json'))
    parser.add_argument('--legacy-file', default=str(HERE / 'verify-profile.py'))
    parser.add_argument('--snapshot')
    parser.add_argument('--output', default=str(HERE / 'last-verified.json'))
    args = parser.parse_args()
    spec = importlib.util.spec_from_file_location('ar0234_legacy_verify', args.legacy_file)
    legacy = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(legacy)
    expected = json.loads(Path(args.expected).read_text(encoding='utf-8'))
    snapshot = json.loads(Path(args.snapshot).read_text(encoding='utf-8')) if args.snapshot else None
    deadline = time.monotonic() + args.timeout
    result = {}
    while True:
        try:
            result = collect(expected, legacy, snapshot)
            if result['all_passed']:
                result['boot_id'] = 'offline-snapshot' if snapshot else Path('/proc/sys/kernel/random/boot_id').read_text().strip()
                if snapshot is None:
                    result['aiq_pid'] = int(subprocess.check_output(
                        ['systemctl', 'show', '-p', 'MainPID', '--value', 'ar0234-color'], timeout=3).decode().strip())
                destination = Path(args.output)
                temporary = destination.with_suffix('.tmp')
                temporary.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
                temporary.replace(destination)
                print('PROFILE_VERIFIED', json.dumps(result), flush=True)
                return
            print('PROFILE_PENDING', json.dumps([k for k, v in result['checks'].items() if not v]), flush=True)
        except (OSError, RuntimeError, ValueError, KeyError) as error:
            print('PROFILE_WAIT', type(error).__name__, str(error), flush=True)
        if snapshot is not None or time.monotonic() >= deadline:
            raise SystemExit('Final profile verification failed: ' + json.dumps(result))
        time.sleep(1.5)

if __name__ == '__main__':
    main()