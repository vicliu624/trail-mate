"""Portable resource invocation and per-target Makefiles/Ninja provenance."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path, PurePosixPath
import shlex
import subprocess
import sys
from types import SimpleNamespace


def configure(esp=False):
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--probe-local-file', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--generation-manifest')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    if esp:
        for name, version in (('rns', '1.6.0'), ('lxmf', '1.3.0')):
            assert importlib.metadata.version(name) == version, f'Install {name}=={version}'
    binary = Path(args.probe_local_file).resolve()
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    manifest_path = Path(args.generation_manifest) if args.generation_manifest else binary.parent/'generation_manifest.json'
    manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))
    before = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
    assert before == manifest['source_sha256'], 'Probe inputs changed since configuration'
    for name, digest in manifest.get('generated_files_sha256', {}).items():
        assert hashlib.sha256((manifest_path.parent/name).read_bytes()).hexdigest() == digest, name
    build_root = next((directory for directory in (binary.parent, *binary.parent.parents)
                       if (directory/'CMakeCache.txt').is_file()), None)
    assert build_root is not None, 'Cannot find the probe build root CMakeCache.txt'
    cache = (build_root/'CMakeCache.txt').read_text(encoding='utf-8')
    generator = next(line.split('=', 1)[1] for line in cache.splitlines()
                     if line.startswith('CMAKE_GENERATOR:INTERNAL='))
    assert generator in ('Ninja', 'Unix Makefiles'), f'Unsupported dependency-audit generator: {generator}'
    prefix = ['wsl', '-d', args.wsl_distribution, '--exec'] if args.wsl_distribution else []
    native_build = PurePosixPath(args.probe).parent if args.wsl_distribution else PurePosixPath(build_root.as_posix())
    if args.wsl_distribution:
        for _ in binary.parent.relative_to(build_root).parts: native_build = native_build.parent
    native_root = manifest['native_repo_root'].rstrip('/') + '/'
    target = 'resource_admission' if esp else 'resource_budget'
    compile_path = build_root/'compile_commands.json'
    assert compile_path.is_file(), 'Configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON'
    records = json.loads(compile_path.read_text(encoding='utf-8-sig'))
    selected, objects = [], []
    for record in records:
        arguments = record.get('arguments') or shlex.split(record['command'])
        object_name = arguments[arguments.index('-o')+1] if '-o' in arguments else record['output']
        if f'CMakeFiles/{target}.dir/' not in object_name.replace('\\', '/'):
            continue
        selected.append(record)
        object_path = (PurePosixPath(record['directory']) if '-o' in arguments else native_build) / object_name
        objects.append(object_path)
        if esp and PurePosixPath(record['file']).name in (
                'main.cpp', 'lxmf_link_manager.cpp', 'lxmf_link_runtime.cpp', 'lxmf_resource_runtime.cpp'):
            assert '-fno-exceptions' in arguments and '-DESP_PLATFORM' in arguments, record['file']
    assert selected, f'No compile records for target {target}'

    def local_build_path(native_path):
        relative = PurePosixPath(native_path).relative_to(native_build)
        return build_root.joinpath(*relative.parts)

    dependency_paths = []
    if generator == 'Ninja':
        object_names = [str(path.relative_to(native_build)) for path in objects]
        dependencies = subprocess.run([*prefix, 'ninja', '-C', str(native_build), '-t', 'deps', *object_names],
            text=True, encoding='utf-8', errors='replace', capture_output=True)
        assert dependencies.returncode == 0, dependencies.stderr
        dependency_paths = [line.strip() for line in dependencies.stdout.splitlines()]
    else:
        for object_path in objects:
            depfile = local_build_path(str(object_path)+'.d')
            assert depfile.is_file(), f'Missing built target dependency file: {depfile}'
            contents = depfile.read_text(encoding='utf-8').replace('\\\n', ' ')
            dependency_paths.extend(shlex.split(contents.split(':', 1)[1]))
    actual_dependencies = set()
    for name in dependency_paths:
        if name.startswith(native_root) and (root/name[len(native_root):]).is_file():
            name = name[len(native_root):]
            assert name in before or (root/name).is_relative_to(build_root), f'Unbound compiled source dependency: {name}'
            before[name] = hashlib.sha256((root/name).read_bytes()).hexdigest()
            actual_dependencies.add(name)
    assert actual_dependencies, f'Empty dependency audit for {target}'
    for path in (Path(__file__), Path(sys.argv[0]).resolve()):
        before[path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    provenance = dict(generator=generator, target=target, build_root=str(native_build),
        target_compile_records=len(selected), target_repository_dependencies=len(actual_dependencies),
        target_compile_records_sha256=hashlib.sha256(json.dumps(selected, sort_keys=True).encode()).hexdigest())
    environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',
                       UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    command = [args.probe]
    if prefix:
        command = [*prefix, 'env', 'ASAN_OPTIONS='+environment['ASAN_OPTIONS'],
                   'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'], args.probe]
    stem = output.stem.removesuffix('-results')
    return SimpleNamespace(args=args, root=root, binary=binary, output=output, manifest=manifest,
        before=before, binary_hash=hashlib.sha256(binary.read_bytes()).hexdigest(), command=command,
        environment=environment, native_log=output.with_name(stem+'-native.log'),
        stderr_log=output.with_name(stem+'-stderr.log'), invocation=[sys.executable, *sys.argv],
        build_provenance=provenance)
