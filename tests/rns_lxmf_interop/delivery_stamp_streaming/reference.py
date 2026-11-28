"""Independent F02 prototype: exact official Q8 targets and streamed delivery PoW."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import tempfile
import inspect
import shlex
import importlib
import marshal

import LXMF
import RNS
import RNS.Stamps as stamps


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def linux_path(path):
    value = str(Path(path).resolve()).replace('\\', '/')
    return '/mnt/' + value[0].lower() + value[2:] if len(value) > 1 and value[1] == ':' else value


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--probe-local-file', type=Path)
    parser.add_argument('--source-revision')
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    probe_file = args.probe_local_file or Path(args.probe)
    if os.name == 'nt' and not args.probe_local_file and args.probe.startswith('/mnt/'):
        probe_file = Path(args.probe[5].upper() + ':' + args.probe[6:])
    probe_file = probe_file.resolve()
    executable = args.probe if args.probe.startswith('/') else linux_path(probe_file)
    manifest_path=probe_file.parent/'generation_manifest.json'
    manifest=json.loads(manifest_path.read_text())
    paths=[root/name for name in manifest['source_sha256']]
    before = {path.relative_to(root).as_posix(): sha(path) for path in paths}
    assert before==manifest['source_sha256'],'Source changed since configuration'
    binary = sha(probe_file)
    for line in (Path(__file__).parent.parent/'requirements-reference.txt').read_text().splitlines():
        if line.strip() and not line.startswith('#'):
            name,version=line.split('==')
            assert importlib.metadata.version(name)==version,line
    assert stamps.COST_FP_BITS == 8 and stamps.MANTISSA_BITS == 33 and stamps.WORKBLOCK_EXPAND_ROUNDS == 3000
    assert hashlib.sha256(','.join(map(str, stamps.TAB)).encode()).hexdigest() == stamps.TAB_DIGEST
    oracle_modules={name:importlib.import_module(name) for name in (
        'RNS.Stamps','RNS.Cryptography.HKDF','RNS.Cryptography.HMAC','RNS.Cryptography.Hashes',
        'RNS.vendor.umsgpack','LXMF.LXMessage','LXMF.LXStamper')}
    oracle_before={name:sha(Path(module.__file__)) for name,module in oracle_modules.items()}
    loaded_code={name:hashlib.sha256(marshal.dumps(getattr(stamps,name).__code__)).hexdigest()
                 for name in ('cost_to_fp','target_from_fp','stamp_workblock','stamp_valid')}
    shared_libraries={}
    if os.name!='nt':
        loader=subprocess.check_output(['ldd',str(probe_file)],text=True)
        for line in loader.splitlines():
            candidate=line.split('=>')[-1].strip().split()[0]
            if candidate.startswith('/'):
                path=Path(candidate).resolve()
                shared_libraries[str(path)]=sha(path)
    RNS.loglevel = RNS.LOG_ERROR
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', executable]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
    cases, transcript = [], []
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors,
                                   text=True, encoding='utf-8')

        def request(text):
            process.stdin.write(text + '\n')
            process.stdin.flush()
            reply = process.stdout.readline().split()
            transcript.append({'request': text, 'reply': reply})
            assert reply and reply[0] == text.split()[0], (text, reply)
            return reply

        try:
            process.stdin.write('INIT 33 ' + str(RNS.Transport.STAMP_COST_CAP * 256) + ' ' + ' '.join(map(str, stamps.TAB)) + '\n')
            process.stdin.flush()
            ready = process.stdout.readline().split()
            assert len(ready) == 5 and ready[0] == 'READY', ready
            retained_bytes, parameters_bytes, native_cases, entropy_bytes = map(int, ready[1:])
            assert retained_bytes <= 1024 and native_cases >= 23
            backend_version=request('VERSION')
            # Every fractional mantissa entry at several integer exponents,
            # including zero, the cap and the immediately adjacent Q8 values.
            target_cases = 0
            for q8 in sorted({integer * 256 + fraction for integer in (0, 3, 12, 99) for fraction in range(256)} | {100 * 256}):
                answer = request(f'TARGET {q8}')
                expected = min(stamps.target_from_fp(q8), (1 << 256) - 1)
                assert answer[1] == '1' and answer[2] == expected.to_bytes(32, 'big').hex(), (q8, answer)
                target_cases += 1
            for q8 in (100 * 256 + 1, 65535, 65536):
                answer = request(f'TARGET {q8}')
                assert answer[1] == '0', answer
                target_cases += 1
            comparison_cases = 0
            for q8 in (0, 1, 63, 64, 255, 256, 832, 2048, 3200, 25599, 25600):
                target = stamps.target_from_fp(q8)
                for value in sorted({max(0, min((1 << 256) - 1, target + delta)) for delta in (-1, 0, 1)}):
                    answer = request(f'CHECK {q8} {value.to_bytes(32, "big").hex()}')
                    assert answer[1] == '1' and (answer[2] == '1') == (value <= target), (q8, value, answer)
                    comparison_cases += 1
            materials = [hashlib.sha256(b'Trail Mate delivery stamp streaming feasibility').digest(), bytes(range(32))]
            prefix_cases=[]
            for material in materials:
                workblock = stamps.stamp_workblock(material, expand_rounds=3000)
                assert len(workblock) == 768000
                base = hashlib.sha256(workblock)
                prefixes=request('PREFIXES '+material.hex())
                assert len(prefixes)==21,prefixes
                for n in range(1,len(prefixes),2):
                    rounds=int(prefixes[n])
                    expected=hashlib.sha256(workblock[:rounds*256]).hexdigest()
                    assert prefixes[n+1]==expected,(rounds,prefixes[n+1],expected)
                    prefix_cases.append({'message_id':material.hex(),'rounds':rounds,'sha256':expected})
                for index, cost in enumerate((0, 3.25, 8, 12.5)):
                    q8 = stamps.cost_to_fp(cost)
                    expand_budget, search_budget = ((1, 1), (4, 7), (3, 128), (4, 256))[index]
                    answer = request(f'RUN {q8} {material.hex()} {bytes(range(16)).hex()} {2**40 + 7} {expand_budget} {search_budget}')
                    assert len(answer) == 14 and answer[1:3] == ['1', '3'], answer
                    assert int(answer[3]) == 3000 and answer[6] == base.hexdigest() and answer[8] == '0', answer
                    candidate = bytes.fromhex(answer[7])
                    target = stamps.target_from_fp(q8)
                    expected_trial = None
                    for trial in range(1 << 20):
                        nonce = hashlib.sha256(material + trial.to_bytes(4, 'big')).digest()
                        attempt = base.copy()
                        attempt.update(nonce)
                        if int.from_bytes(attempt.digest(), 'big') <= target:
                            expected_trial = trial + 1
                            assert nonce == candidate and int(answer[4]) == expected_trial, answer
                            break
                    assert expected_trial is not None
                    assert stamps.stamp_valid(candidate, cost, workblock)
                    message = LXMF.LXMessage(None, None, destination_hash=bytes(16), source_hash=bytes([1]) * 16)
                    message.hash = message.message_id = material
                    message.stamp = candidate
                    assert message.validate_stamp(cost)
                    cases.append({'cost': cost, 'cost_q8': q8, 'message_id': material.hex(), 'stamp': candidate.hex(),
                                  'trials': expected_trial, 'polls': int(answer[5]), 'expand_budget': expand_budget,
                                  'search_budget': search_budget, 'streamed_sha256': answer[6],
                                  'allocation_attempts': int(answer[8]), 'max_native_poll_ns': int(answer[9]),
                                  'max_native_poll_cpu_ns': int(answer[10]), 'total_native_poll_cpu_ns': int(answer[11]),
                                  'max_expand_delta':int(answer[12]),'max_search_delta':int(answer[13]),
                                  'official_rns_valid': True, 'official_lxmf_valid': True})
        finally:
            try:
                process.stdin.close()
            except BrokenPipeError:
                pass
            process.wait()
            errors.seek(0)
            stderr = errors.read().decode('utf-8', errors='replace')
            args.output.with_suffix('.stderr.log').write_text(stderr, encoding='utf-8')
            args.output.with_suffix('.transcript.json').write_text(json.dumps(transcript, indent=2), encoding='utf-8')
            args.output.with_suffix('.exit.json').write_text(json.dumps({'command': command, 'exit_code': process.returncode}, indent=2), encoding='utf-8')
        assert process.returncode == 0, stderr
        assert not any(marker in stderr for marker in ('AddressSanitizer','LeakSanitizer','runtime error:')),stderr
    after = {path.relative_to(root).as_posix(): sha(path) for path in paths}
    assert before == after and binary == sha(probe_file), 'Prototype source/binary changed during differential run'
    oracle_after={name:sha(Path(module.__file__)) for name,module in oracle_modules.items()}
    assert oracle_before==oracle_after,'Oracle source changed during replay'
    assert all(sha(Path(path))==expected for path,expected in shared_libraries.items()),'Native shared library changed during replay'
    catalog=probe_file.parent/'compile_commands.json'
    entries=[entry for entry in json.loads(catalog.read_text()) if 'delivery_stamp_streaming.dir' in entry.get('command','')]
    assert len(entries)==1,entries
    entry=entries[0]
    tokens=shlex.split(entry['command'])
    assert '-fsanitize=address,undefined' in tokens and '-fno-sanitize-recover=all' in tokens and not any(t.startswith('-fno-sanitize=') for t in tokens)
    build_dir=Path(entry['directory'])
    if os.name=='nt' and str(build_dir).replace('\\','/').startswith('/mnt/'):
        value=str(build_dir).replace('\\','/'); build_dir=Path(value[5].upper()+':'+value[6:])
    obj=build_dir/tokens[tokens.index('-o')+1]
    assert obj.stat().st_mtime_ns>=max(p.stat().st_mtime_ns for p in paths if p.suffix in ('.h','.cpp')),'Stale object'
    assert probe_file.stat().st_mtime_ns>=obj.stat().st_mtime_ns,'Stale link'
    stack_file=Path(str(obj).removesuffix('.o')+'.su')
    assert stack_file.exists(),stack_file
    report = {'requirement': 'F02 prototype only', 'source_revision': args.source_revision or subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'New independent fixed-job acceptance prototype only; real pinned RNS/LXMF delivery-stamp validation. No existing sender/adapter/store/PN code is changed, no ticket persistence or actual enforcing-recipient business path, no ESP backend/timing/stack/heap/OOM/watchdog acceptance.',
              'profile': {'message_id_bytes': 32, 'delivery_expand_rounds': 3000, 'expanded_bytes_not_retained_by_job': 768000,
                          'q8_bits': 8, 'mantissa_bits': 33, 'authoritative_table_digest': stamps.TAB_DIGEST},
              'retained_job_bytes': retained_bytes, 'shared_fixture_parameter_bytes': parameters_bytes,
              'entropy_fixture_bytes':entropy_bytes,
              'hard_poll_limits':{'expansion_rounds':4,'search_trials':256},
              'backend_compiled':bytes.fromhex(backend_version[1]).decode(),'backend_runtime':bytes.fromhex(backend_version[2]).decode(),
              'memory_scope': 'Job sizeof is separate from immutable shared parameters, entropy collaborator, stack and process/library memory. C++ new and OpenSSL allocation hooks reject allocations during job calls; zero attempts observed. Native figures do not establish an ESP RAM budget.',
              'native_contract_cases': native_cases, 'official_target_cases': target_cases,
              'inclusive_comparison_cases': comparison_cases, 'official_generation_cases': len(cases), 'cases': cases,
              'prefix_cases':prefix_cases,'streamed_prefix_cases':len(prefix_cases),
              'compile_commands':entries,'compile_commands_sha256':sha(catalog),'object_sha256':sha(obj),
              'native_stack_usage':stack_file.read_text(),'native_stack_usage_sha256':sha(stack_file),
              'source_sha256': before, 'source_stable': before == after, 'binary_sha256': binary,
              'oracle_source_sha256':oracle_before,'oracle_sources_stable':oracle_before==oracle_after,
              'oracle_loaded_code_sha256':loaded_code,'shared_library_sha256':shared_libraries,
              'probe_exit_code': process.returncode, 'sanitizers': 'Probe C++ ASan+UBSan, no exception; dynamically linked OpenSSL uses its own build',
              'official_source_sha256': {'RNS/Stamps.py': sha(Path(stamps.__file__)), 'LXMF/LXMessage.py': sha(Path(LXMF.__file__).with_name('LXMessage.py'))},
              'official_function_sha256':{name:hashlib.sha256(inspect.getsource(getattr(stamps,name)).encode()).hexdigest() for name in ('cost_to_fp','target_from_fp','stamp_workblock','stamp_valid')}}
    args.output.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({key: value for key, value in report.items() if key not in ('cases', 'source_sha256', 'native_stack_usage', 'compile_commands', 'prefix_cases')}, indent=2))


if __name__ == '__main__':
    main()
