"""Actual shared UI + Linux SQLite owner restart/fault scenarios.

Run on the same host as the native probe. Every step is a fresh process; only
the real settings database survives. Synthetic public keys/destinations only.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    probe = args.probe.resolve()
    root = Path(__file__).resolve().parents[3]
    manifest = json.loads((probe.parent / 'generation_manifest.json').read_text())
    sources = manifest['source_sha256']
    assert all(hashlib.sha256((root / name).read_bytes()).hexdigest() == digest
               for name, digest in sources.items())
    binary_hash = hashlib.sha256(probe.read_bytes()).hexdigest()
    cases = []
    diagnostics = []

    with tempfile.TemporaryDirectory(prefix='group-lifecycle-', dir=probe.parent) as temporary:
        work = Path(temporary)

        def invoke(directory, operation, identity=17, fault=None, at=None):
            command = [str(probe), str(directory), operation, str(identity)]
            if fault is not None:
                command += [fault, str(at)]
            run = subprocess.run(command, capture_output=True, text=True)
            diagnostics.append(run.stderr)
            assert run.returncode in (0, 86), (command, run.returncode, run.stdout, run.stderr)
            if run.returncode == 86:
                assert fault.endswith('crash-after'), command
                return {'crashed': True, 'exit': 86}
            return json.loads(next(line for line in run.stdout.splitlines() if line.startswith('{')))

        def directory(name):
            result = work / name
            result.mkdir()
            invoke(result, 'seed')
            return result

        def record(name, ok, steps):
            cases.append({'name': name, 'compatible': bool(ok), 'steps': steps})

        def paired(observed, configured, first):
            return (observed['loaded_config'] and observed['journal_idle'] and
                    observed['configured'] == configured and
                    observed['key_present'] == configured and observed['key_first'] == first)

        for operation in ('save_pending', 'save_rename', 'save_rotate', 'delete_pending'):
            job = directory('normal-' + operation)
            if operation != 'save_pending':
                assert invoke(job, 'save_pending')['saved_notice']
            response = invoke(job, operation)
            result = invoke(job, 'inspect')
            configured = operation != 'delete_pending'
            first = 187 if operation == 'save_rotate' else 170 if configured else 0
            record('normal-' + operation,
                   paired(result, configured, first) and not response['error'] and
                   (operation == 'delete_pending' or response['saved_notice']), [response, result])

        job = directory('explicit-create-and-edit')
        for operation in ('delete_pending', 'save_stale', 'save_blank'):
            response = invoke(job, operation)
            record(operation + '-empty', response['error'] and response['writes'] == 0 and
                   (operation == 'save_blank' or response['missing']) and paired(response, False, 0), [response])
        assert invoke(job, 'save_pending')['saved_notice']
        assert invoke(job, 'save_collision_source')['saved_notice']
        for operation, reason in (('save_duplicate', 'duplicate'), ('save_redirect', 'redirected')):
            response = invoke(job, operation)
            result = invoke(job, 'inspect')
            other = invoke(job, 'inspect_collision_source')
            record(operation, response[reason] and response['writes'] == 0 and
                   not response['saved_notice'] and paired(result, True, 170) and
                   result['groups'] == 2 and paired(other, True, 187), [response, result, other])
        response = invoke(job, 'upsert')
        result = invoke(job, 'inspect')
        record('noninteractive-upsert-preserved', paired(result, True, 204), [response, result])
        response = invoke(job, 'delete_pending', fault='fail-after', at=1)
        result = invoke(job, 'inspect')
        record('delete-distinguishes-uncertain-from-absent',
               response['recovery_pending'] and not response['missing'] and paired(result, True, 204),
               [response, result])

        for operation in ('save_key_failure', 'save_metadata_failure'):
            job = directory(operation)
            response = invoke(job, operation)
            result = invoke(job, 'inspect')
            record(operation, paired(result, False, 0) and response['error'] and
                   not response['saved_notice'], [response, result])

        for operation in ('save_pending', 'save_rotate', 'delete_pending'):
            for fault in ('crash-after', 'fail-before', 'fail-after'):
                for at in range(1, 6):
                    name = f'{operation}-{fault}-{at}'
                    job = directory(name)
                    if operation != 'save_pending':
                        assert invoke(job, 'save_pending')['saved_notice']
                    response = invoke(job, operation, fault=fault, at=at)
                    result = invoke(job, 'inspect')
                    # Prepared/effects-only operations abort; the explicit
                    # committed marker determines the recoverable new state.
                    after = at >= 4 if fault != 'fail-before' else at >= 5
                    if operation == 'save_pending':
                        configured, first = after, 170 if after else 0
                    elif operation == 'delete_pending':
                        configured, first = not after, 0 if after else 170
                    else:
                        configured, first = True, 187 if after else 170
                    ok = paired(result, configured, first)
                    if fault != 'crash-after':
                        ok &= response['error'] and not response['saved_notice']
                    record(name, ok, [response, result])

        job = directory('four-interrupted-adds')
        steps = []
        for identity in range(17, 21):
            steps.append(invoke(job, 'save_pending', identity, 'crash-after', 2))
            steps.append(invoke(job, 'inspect', identity))
        steps.append(invoke(job, 'save_pending', 21))
        steps.append(invoke(job, 'inspect', 21))
        record('four-interrupted-adds-do-not-consume-capacity',
               all(paired(value, False, 0) for value in steps[1:8:2]) and
               paired(steps[-1], True, 170) and steps[-2]['saved_notice'] and
               steps[-1]['groups'] == 1, steps)

        for operation in ('save_pending', 'save_rotate', 'delete_pending'):
            for initial_cut, recovery_writes in ((2, 4), (4, 2)):
                for at in range(1, recovery_writes + 1):
                    name = f'{operation}-recover-cut-{initial_cut}-{at}'
                    job = directory(name)
                    if operation != 'save_pending':
                        assert invoke(job, 'save_pending')['saved_notice']
                    invoke(job, operation, fault='crash-after', at=initial_cut)
                    response = invoke(job, 'inspect', fault='recover-crash-after', at=at)
                    result = invoke(job, 'inspect')
                    after = initial_cut == 4
                    if operation == 'save_pending':
                        configured, first = after, 170 if after else 0
                    elif operation == 'delete_pending':
                        configured, first = not after, 0 if after else 170
                    else:
                        configured, first = True, 187 if after else 170
                    record(name, response.get('crashed') and paired(result, configured, first), [response, result])

            job = directory(operation + '-repeated-recovery')
            if operation != 'save_pending':
                assert invoke(job, 'save_pending')['saved_notice']
            invoke(job, operation, fault='crash-after', at=2)
            steps = [invoke(job, 'inspect', fault='recover-crash-after', at=1) for _ in range(3)]
            steps += [invoke(job, 'inspect'), invoke(job, 'inspect')]
            configured = operation != 'save_pending'
            first = 170 if configured else 0
            record(operation + '-repeated-recovery-is-idempotent',
                   all(value.get('crashed') for value in steps[:3]) and
                   all(paired(value, configured, first) for value in steps[3:]), steps)

        for initial_cut, recovery_writes in ((2, 4), (4, 2)):
            for failure in ('fail-before', 'fail-after'):
                for at in range(1, recovery_writes + 1):
                    name = f'recovery-{initial_cut}-{failure}-{at}'
                    job = directory(name)
                    invoke(job, 'save_pending', fault='crash-after', at=initial_cut)
                    response = invoke(job, 'inspect_unrecoverable', fault='recover-' + failure, at=at)
                    result = invoke(job, 'inspect')
                    after = initial_cut == 4
                    record(name, not response['loaded_config'] and
                           paired(result, after, 170 if after else 0), [response, result])

        job = directory('unknown-key')
        invoke(job, 'save_pending', fault='crash-after', at=2)
        invoke(job, 'raw_key_c')
        result = invoke(job, 'inspect_unrecoverable')
        record('recovery-never-overwrites-an-unknown-key',
               not result['loaded_config'] and not result['journal_idle'] and
               not result['key_present'] and result['stored_first'] == 204, [result])

        job = directory('corrupt-journal')
        invoke(job, 'save_pending', fault='crash-after', at=2)
        invoke(job, 'raw_corrupt')
        result = invoke(job, 'inspect_unrecoverable')
        record('corrupt-journal-fails-closed', not result['loaded_config'] and
               not result['journal_idle'] and not result['key_present'] and
               result['stored_first'] == 170, [result])

        for at in (2, 4):
            job = directory(f'factory-reset-{at}')
            invoke(job, 'save_pending', fault='crash-after', at=at)
            response = invoke(job, 'raw_reset')
            result = invoke(job, 'inspect')
            record(f'factory-reset-clears-journal-without-revival-{at}',
                   paired(result, False, 0) and result['clock_retained'], [response, result])

        job = directory('metadata-string-padding')
        invoke(job, 'save_pending')
        invoke(job, 'save_rotate', fault='crash-after', at=3)
        invoke(job, 'raw_padding')
        result = invoke(job, 'inspect_unrecoverable')
        record('logical-metadata-match-ignores-serialized-name-tail', paired(result, True, 170), [result])

        job = directory('configuration-admission')
        for operation, expected_import, expected_reset in (('admission', 0, True), ('admission_leased', 1, False)):
            result = invoke(job, operation)
            record(operation, result['import_result'] == expected_import and
                   result['reset_admitted'] == expected_reset and result['writes'] == 0, [result])
        invoke(job, 'save_pending', fault='crash-after', at=2)
        result = invoke(job, 'raw_admission')
        record('pending-journal-blocks-import-and-reset', result['import_result'] == 1 and
               not result['reset_admitted'] and result['writes'] == 0 and not result['journal_idle'], [result])

    stable = all(hashlib.sha256((root / name).read_bytes()).hexdigest() == digest
                 for name, digest in sources.items())
    binary_stable = hashlib.sha256(probe.read_bytes()).hexdigest() == binary_hash
    clean = not any(marker in ''.join(diagnostics)
                    for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer'))
    report = {'passed': sum(case['compatible'] for case in cases), 'total': len(cases),
              'source_stable': stable, 'binary_stable': binary_stable,
              'sanitizer_diagnostics_absent': clean, 'source_sha256': sources,
              'binary_sha256': binary_hash, 'cases': cases,
              'scope': 'Actual shared save/delete callbacks, Linux config edit/persist/load/flush, '
                       'shared journal/key ownership, and SQLite provider; interception only at '
                       'completed blob API boundaries. LVGL and mesh application are collaborators. '
                       'Not physical power-cut, complete GUI, ESP TMS/NVS or import acceptance.'}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in ('passed', 'total', 'source_stable',
          'binary_stable', 'sanitizer_diagnostics_absent')}))
    for case in cases:
        if not case['compatible']:
            print(json.dumps(case))
    raise SystemExit(0 if report['passed'] == report['total'] and stable and binary_stable and clean else 1)


if __name__ == '__main__':
    main()
