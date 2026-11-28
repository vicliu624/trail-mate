"""Cold-process correctness replay for the real Linux GROUP import boundary."""
import argparse
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import time
import traceback


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def database_digest(path):
    with closing(sqlite3.connect('file:' + path.as_posix() + '?mode=ro', uri=True)) as db:
        rows = db.execute('SELECT hex(namespace),hex(key),hex(kind),hex(payload),updated_at FROM settings ORDER BY namespace,key').fetchall()
    encoded = ''.join('|'.join(map(str, row)) + '\n' for row in rows).encode()
    return hashlib.sha256(encoded).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True, help='Source-bound small-target build receipt')
    parser.add_argument('--state-root', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    manifest = json.loads(args.manifest.read_text(encoding='utf-8-sig'))
    assert manifest['configure_exit'] == manifest['build_exit'] == 0 and manifest['eligible_for_replay'] is True
    assert args.probe.resolve() == Path(manifest['executable']['path']).resolve()
    assert sha(args.probe) == manifest['executable']['sha256']
    assert all(sha(root / name) == digest for name, digest in manifest['source_sha256'].items())
    assert not args.state_root.exists(), 'Use fresh caller-owned test state'
    args.state_root.mkdir(parents=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    manifest_hash = sha(args.manifest)
    binary_hash = sha(args.probe)
    cases, processes = [], []
    variants = ('unchanged', 'rename', 'reorder', 'disabled', 'full_hash', 'replace_one', 'replace_all',
                'free_slot', 'heal_orphan', 'late_key', 'corrupt', 'duplicate_key', 'duplicate_metadata', 'journal')
    failure = None
    try:
        for mode in ('normal', 'protected'):
            selected = variants + (('base_mismatch', 'receipt_sql_failure') if mode == 'protected' else ())
            for variant in selected:
                state = args.state_root / (mode + '-' + variant)
                state.mkdir()
                attempt = None
                for phase in ('seed', 'attempt', 'verify'):
                    command = [str(args.probe), phase, variant, mode, str(state.resolve())]
                    if phase == 'verify':
                        command.append(attempt.get('restart_digest', attempt['after']))
                    environment = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=1:halt_on_error=1',
                                   'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'}
                    started = time.time()
                    completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=environment)
                    stem = mode + '-' + variant + '-' + phase
                    (args.output.parent / (stem + '.stdout.bin')).write_bytes(completed.stdout)
                    (args.output.parent / (stem + '.stderr.bin')).write_bytes(completed.stderr)
                    clean = not any(token in completed.stderr for token in (b'AddressSanitizer', b'LeakSanitizer', b'runtime error:'))
                    process = {'command': command, 'exit': completed.returncode, 'seconds': time.time() - started,
                               'stdout_sha256': hashlib.sha256(completed.stdout).hexdigest(),
                               'stderr_sha256': hashlib.sha256(completed.stderr).hexdigest(), 'sanitizer_clean': clean}
                    processes.append(process)
                    assert completed.returncode == 0 and clean, (stem, completed.returncode, completed.stderr.decode(errors='replace'))
                    lines = [line for line in completed.stdout.decode('utf-8').splitlines() if line.startswith('{')]
                    assert len(lines) == 1, (stem, completed.stdout)
                    observed = json.loads(lines[0])
                    if phase == 'attempt':
                        attempt = observed
                        assert database_digest(state / 'settings/trailmate.sqlite3') == observed.get('restart_digest', observed['after'])
                        if not observed['accepted']:
                            assert observed['before'] == observed['after'] and not observed['fence']
                    cases.append({'mode': mode, 'variant': variant, **observed})
    except BaseException as error:
        failure = {'error': repr(error), 'traceback': traceback.format_exc()}
    stable = all(sha(root / name) == digest for name, digest in manifest['source_sha256'].items())
    report = {'scope': 'Actual complete LinuxTmsImport normal/protected commit, real LinuxTmsDocument, SQLite settings/key providers and OpenSSL-backed SHA. Synthetic state and cold processes only. No devices, RF, common runtime, ESP, physical power-loss or pressure/OOM acceptance.',
              'manifest_sha256': manifest_hash, 'build_manifest': manifest, 'source_stable': stable,
              'binary_stable': sha(args.probe) == binary_hash, 'manifest_stable': sha(args.manifest) == manifest_hash,
              'cases': cases, 'processes': processes, 'failure': failure,
              'passed': failure is None and stable and sha(args.probe) == binary_hash and sha(args.manifest) == manifest_hash}
    args.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'passed': report['passed'], 'processes': len(processes), 'observations': len(cases), 'failure': failure}))
    raise SystemExit(0 if report['passed'] else 1)


if __name__ == '__main__':
    main()
