#!/usr/bin/env python3
"""Build a small real SQLite identity/signature/announcement test, not a worker."""
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / '.codex-build/user-identity-policy/packets'


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    paths = ['tests/user_identity_policy/test_packets.cpp',
             'modules/core_chat/src/runtime/self_identity_policy.cpp',
             'modules/core_sys/src/sys/clock.cpp',
             'platform/linux/common/src/platform/linux/runtime_paths.cpp',
             'platform/linux/common/src/platform/ui/settings_store.cpp',
             'platform/linux/common/src/chat/linux_reticulum_announce.cpp',
             'platform/linux/common/src/mesh/linux_reticulum_identity.cpp',
             'platform/linux/common/src/platform/linux/identity_owner_lease.cpp',
             'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp']
    prefix = 'modules/core_chat/src/infra/meshcore/crypto/ed25519/'
    paths += [prefix + name for name in ('fe.c', 'sc.c', 'ge.c', 'sha512.c', 'keypair.c', 'sign.c', 'verify.c', 'key_exchange.c')]
    inputs = [*paths, 'modules/core_chat/include/chat/runtime/user_identity_policy.h']
    before = {path: hashlib.sha256((ROOT / path).read_bytes()).hexdigest() for path in inputs}
    cmake = '''cmake_minimum_required(VERSION 3.20)
project(identity_packets LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
add_executable(identity_packets
''' + ''.join('    "' + str(ROOT / path) + '"\n' for path in paths) + ''')
target_compile_features(identity_packets PRIVATE cxx_std_20)
target_compile_definitions(identity_packets PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(identity_packets PRIVATE "''' + str(ROOT) + '''/platform/linux/common/include"
    "''' + str(ROOT) + '''/modules/core_chat/include" "''' + str(ROOT) + '''/modules/core_sys/include")
target_compile_options(identity_packets PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
target_link_options(identity_packets PRIVATE -fsanitize=address,undefined -no-pie)
target_link_libraries(identity_packets PRIVATE OpenSSL::Crypto SQLite::SQLite3)
'''
    source = BUILD / 'source'
    source.mkdir(exist_ok=True)
    (source / 'CMakeLists.txt').write_text(cmake)
    for command, name in ((['cmake', '-S', str(source), '-B', str(BUILD), '-G', 'Ninja'], 'configure.log'),
                          (['cmake', '--build', str(BUILD), '--parallel', '2'], 'build.log')):
        result = subprocess.run(command, capture_output=True)
        (BUILD / name).write_bytes(result.stdout + b'\n' + result.stderr)
        if result.returncode:
            raise RuntimeError(name + ' failed: ' + str(result.returncode))
    native = BUILD / 'identity_packets'
    result = subprocess.run([str(native)], capture_output=True, text=True)
    (BUILD / 'wire.log').write_text(result.stdout)
    (BUILD / 'native.stderr').write_text(result.stderr)
    after = {path: hashlib.sha256((ROOT / path).read_bytes()).hexdigest() for path in inputs}
    wires = [line[5:] for line in result.stdout.splitlines() if line.startswith('WIRE ')]
    report = dict(native_exit=result.returncode, stderr=result.stderr, source_stable=before == after,
                  sources=before, native_sha256=hashlib.sha256(native.read_bytes()).hexdigest(), wires=wires,
                  scope=__doc__)
    (BUILD / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    assert result.returncode == 0 and not result.stderr and before == after and len(wires) == 10
    print(json.dumps(dict(native_exit=0, wires=len(wires), source_stable=True)))


if __name__ == '__main__':
    BUILD.mkdir(parents=True, exist_ok=True)
    try:
        main()
    except BaseException:
        (BUILD / 'exit.txt').write_text('1')
        raise
    (BUILD / 'exit.txt').write_text('0')
