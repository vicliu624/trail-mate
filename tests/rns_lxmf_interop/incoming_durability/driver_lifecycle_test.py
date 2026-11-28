"""Check that failed probe startup and repeated cleanup reap actual processes."""
import ast
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import patch


source = Path(__file__).with_name('fault_reference.py')
tree = ast.parse(source.read_text(encoding='utf-8'), filename=str(source))
native_class = next(node for node in tree.body if isinstance(node, ast.ClassDef) and node.name == 'Native')
root = source.resolve().parents[3]
exits, diagnostics, traces = [], [], []
namespace = dict(Path=Path, subprocess=subprocess, tempfile=tempfile, root=root,
    args=SimpleNamespace(output=root / '.tmp/20261112-rns-acceptance/incoming_durability/lifecycle.json'),
    command=[sys.executable, '-c', 'import sys; print("INVALID", flush=True); sys.stdin.read()'],
    exits=exits, diagnostics=diagnostics, traces=traces)
exec(compile(ast.Module(body=[native_class], type_ignores=[]), str(source), 'exec'), namespace)
Native = namespace['Native']

try:
    Native('startup_failure')
except AssertionError:
    pass
else:
    raise AssertionError('Invalid startup must fail')
assert exits == [0] and len(diagnostics) == 1

native = Native.__new__(Native)
native.closed = False
native.errors = tempfile.TemporaryFile()
native.process = subprocess.Popen([sys.executable, '-c', 'import sys; sys.stdin.read()'],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=native.errors, text=True)
native.close()
native.close()
assert exits == [0, 0] and len(diagnostics) == 2 and native.process.poll() == 0

with patch.object(subprocess, 'Popen', side_effect=OSError('test launch failure')):
    try:
        Native('launch_failure')
    except OSError:
        pass
    else:
        raise AssertionError('Launch failure must propagate')
assert exits == [0, 0] and len(diagnostics) == 3
print('Probe lifecycle: startup failure, launch failure and idempotent cleanup passed; both child exits = 0')
