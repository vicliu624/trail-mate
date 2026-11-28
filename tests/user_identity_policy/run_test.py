#!/usr/bin/env python3
"""Compile real identity policies and complete application method extracts.

The receiver fixtures model config/adapter/contact ports, not the full worker,
SQLite durability, LVGL callback execution, ESP runtime or physical hardware.
"""
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / '.codex-build/user-identity-policy'
METHODS = (
    ('platform/linux/common/src/app/linux_app_services.cpp', 'void LinuxAppServices::seedDefaultIdentity()'),
    ('platform/linux/common/src/app/linux_app_services.cpp', 'void LinuxAppServices::syncLocalIdentity()'),
    ('platform/linux/common/src/app/linux_app_facade.cpp', 'void MinimalLinuxAppFacade::getEffectiveUserInfo('),
    ('platform/esp/arduino_common/src/app_context.cpp', 'void AppContext::getEffectiveUserInfo('),
    ('platform/esp/arduino_common/src/app_context.cpp', 'void AppContext::applyUserInfo()'),
)


def extract(path, signature):
    source = path.read_text(encoding='utf-8')
    begin = source.index(signature)
    opening = source.index('{', begin)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == '{':
            depth += 1
        elif source[index] == '}':
            depth -= 1
            if not depth:
                return source[begin:index + 1]
    raise RuntimeError('Unclosed method: ' + signature)


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    reports = []
    for namespace, output, members in (
        ('trailmate::linux_app', 'linux-services.inc', METHODS[:2]),
        ('trailmate::cardputer_zero::linux_ui', 'linux-facade.inc', METHODS[2:3]),
        ('app', 'esp-context.inc', METHODS[3:]),
    ):
        bodies = []
        for relative, signature in members:
            body = extract(ROOT / relative, signature)
            reports.append({'source': relative, 'signature': signature,
                            'sha256': hashlib.sha256(body.encode()).hexdigest()})
            bodies.append(body)
        (BUILD / output).write_text('namespace ' + namespace + '\n{\n' + '\n'.join(bodies) + '\n}\n')
    native = BUILD / 'user-identity-policy-test'
    inputs = [ROOT / 'tests/user_identity_policy/test_policy.cpp',
              ROOT / 'modules/core_chat/src/runtime/self_identity_policy.cpp',
              ROOT / 'modules/core_chat/include/chat/runtime/user_identity_policy.h',
              *[ROOT / relative for relative, _ in METHODS]]
    before = {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    subprocess.run(['g++', '-std=c++17', '-g', '-O1', '-fno-omit-frame-pointer',
                    '-fsanitize=address,undefined', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(ROOT / 'modules/core_chat/include'), '-I' + str(BUILD),
                    str(inputs[0]), str(inputs[1]), '-o', str(native)], check=True)
    result = subprocess.run([str(native)], text=True, capture_output=True)
    print(result.stdout, end='')
    if result.stderr:
        print(result.stderr, end='')
    after = {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    report = {'native_exit': result.returncode, 'stderr': result.stderr,
              'stable_inputs': before == after, 'inputs': before, 'methods': reports,
              'native_sha256': hashlib.sha256(native.read_bytes()).hexdigest(),
              'scope': __doc__, 'output': result.stdout}
    (BUILD / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    if result.returncode or result.stderr or before != after:
        raise SystemExit('Identity verification failed; see result.json')


if __name__ == '__main__':
    main()
