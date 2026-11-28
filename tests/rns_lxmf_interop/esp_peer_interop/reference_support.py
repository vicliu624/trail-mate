"""Common invocation and provenance boundaries for the ESP peer references."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import sys
from types import SimpleNamespace


def configure(corpora=(), outgoing=False):
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--probe-local-file', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--generation-manifest')
    for corpus in corpora:
        parser.add_argument(f'--{corpus}-corpus', required=True)
    if outgoing:
        parser.add_argument('--outgoing', action='store_true')
        parser.add_argument('--public-sender', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    pins = root / 'tests/rns_lxmf_interop/requirements-reference.txt'
    for line in pins.read_text(encoding='utf-8').splitlines():
        if line.strip() and not line.startswith('#'):
            name, version = line.strip().split('==')
            assert importlib.metadata.version(name) == version, f'Install pinned oracle {line}'
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    binary = Path(args.probe_local_file)
    manifest_path = Path(args.generation_manifest) if args.generation_manifest else binary.parent / 'generation_manifest.json'
    manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))
    before = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
    assert before == manifest['source_sha256'], 'Probe inputs changed since configuration'
    for name, expected in manifest['generated_files_sha256'].items():
        assert hashlib.sha256((manifest_path.parent / name).read_bytes()).hexdigest() == expected, name
    corpus_hashes = {str(Path(getattr(args, f'{name}_corpus')).resolve()):
                     hashlib.sha256(Path(getattr(args, f'{name}_corpus')).read_bytes()).hexdigest()
                     for name in corpora}
    for name in corpus_hashes:
        corpus = json.loads(Path(name).read_text(encoding='utf-8-sig'))
        assert corpus['source_revision'] == args.source_revision, f'Corpus revision mismatch: {name}'
        assert corpus['cases'], f'Empty corpus: {name}'
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
    return SimpleNamespace(args=args, root=root, output=output, binary=binary, manifest=manifest,
                           before=before, binary_hash=hashlib.sha256(binary.read_bytes()).hexdigest(), command=command,
                           corpus_hashes=corpus_hashes, invocation=[sys.executable, *sys.argv])
