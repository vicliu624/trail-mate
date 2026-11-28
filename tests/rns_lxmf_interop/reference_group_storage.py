"""Exercise GROUP key lifecycle against actual Linux settings_store/SQLite."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--source-manifest', required=True)
    parser.add_argument('--output', required=True)
    args = parser.parse_args()
    cases = []
    stderr = []
    parent = Path(args.output).resolve().parent
    with tempfile.TemporaryDirectory(prefix='group-storage-', dir=parent) as directory:
        local = Path(directory)
        root = ('/mnt/' + local.drive[0].lower() + '/' + '/'.join(local.parts[1:])) if args.wsl_distribution else str(local)

        def check(name, operation, predicate):
            command = ['env',
                       'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
                       'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe, root, operation]
            if args.wsl_distribution:
                command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
            run = subprocess.run(command, capture_output=True)
            errors = run.stderr.decode('utf-8', errors='replace')
            stderr.append(errors)
            result = json.loads(run.stdout.decode('utf-8')) if run.stdout else None
            sanitizer_clean = not any(x in errors for x in ('ERROR: AddressSanitizer', 'runtime error:', 'LeakSanitizer', 'AddressSanitizer:DEADLYSIGNAL'))
            match = run.returncode == 0 and sanitizer_clean and result is not None and bool(predicate(result))
            cases.append({'name': name, 'operation': operation, 'native_exit': run.returncode,
                          'sanitizer_clean': sanitizer_clean, 'observed': result, 'compatible': match})
            if run.returncode != 0 or result is None:
                raise RuntimeError('Storage probe failed: ' + errors)

        check('initial_missing', 'load', lambda r: r['result'] == 1 and r['size'] == 0)
        check('persist32', 'save32', lambda r: r['result'] == 0)
        check('separate_process_reload32', 'load', lambda r: r['result'] == 0 and r['size'] == 32 and r['bytes_match'])
        check('destination_binding', 'other', lambda r: r['result'] == 1 and r['size'] == 0)
        check('rotate64', 'rotate64', lambda r: r['result'] == 0)
        check('separate_process_reload64', 'load', lambda r: r['result'] == 0 and r['size'] == 64 and r['bytes_match'])
        check('sqlite_rejected_rotation', 'fail_rotate', lambda r: r['result'] == 5)
        check('failed_rotation_preserves_durable_key', 'load', lambda r: r['result'] == 0 and r['size'] == 64 and r['bytes_match'])
        check('erase', 'erase', lambda r: r['result'] == 0)
        check('separate_process_confirm_erase', 'load', lambda r: r['result'] == 1 and r['size'] == 0)
        check('recreate_before_reset', 'save32', lambda r: r['result'] == 0)
        check('failed_reset_preserves_key_and_write_admission', 'fail_reset',
              lambda r: not r['committed'] and r['result'] == 0 and r['size'] == 32 and r['bytes_match'] and r['write_result'] == 0)
        check('separate_process_after_failed_reset', 'load', lambda r: r['result'] == 0 and r['size'] == 32 and r['bytes_match'])
        check('factory_reset_clears_and_blocks_late_write', 'reset',
              lambda r: r['committed'] and r['result'] == 1 and r['size'] == 0 and r['write_result'] in (3, 5))
        check('separate_process_after_reset', 'load', lambda r: r['result'] == 1 and r['size'] == 0)
        check('late_write_not_persisted_after_reset', 'other', lambda r: r['result'] == 1 and r['size'] == 0)
        check('unrelated_namespace_preserved', 'control', lambda r: r['committed'])
    report = {'scope': 'Actual production GROUP key helper and Linux SQLite settings backend; separate processes and injected SQL write failure. No ESP NVS power-loss, UI or radio claim.',
              'source_revision': args.source_revision,
              'source_manifest': json.loads(Path(args.source_manifest).read_text(encoding='utf-8-sig')),
              'stderr': stderr, 'cases': cases, 'compatible': sum(c['compatible'] for c in cases), 'total': len(cases)}
    Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({'compatible': report['compatible'], 'total': report['total'],
                      'failed': [c['name'] for c in cases if not c['compatible']]}))
    raise SystemExit(0 if all(c['compatible'] for c in cases) else 1)


if __name__ == '__main__':
    main()
