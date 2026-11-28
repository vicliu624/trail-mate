#!/usr/bin/env python3
"""Run complete edit-tracking callbacks with an existing native LVGL archive.

This exercises real textarea events and production tracking/decision functions,
not the complete Settings dialog or its configuration commit port. The borrowed
LVGL archive retains its original instrumentation; only the driver is rebuilt.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess
from run_test import extract

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / '.codex-build/user-identity-policy/text-events'


def include_define_flags(tokens, directory):
    """Reuse the archive's header configuration, not its unrelated build flags."""
    result = []
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token in ('-I', '-isystem', '-iquote', '-idirafter', '-include', '-D'):
            if index + 1 >= len(tokens):
                raise RuntimeError('Incomplete compiler flag: ' + token)
            value = tokens[index + 1]
            if token != '-D' and not Path(value).is_absolute():
                value = str((directory / value).resolve())
            result += [token, value]
            index += 2
            continue
        if token.startswith('-D'):
            result.append(token)
        elif token.startswith('-I'):
            value = token[2:]
            if not Path(value).is_absolute():
                value = str((directory / value).resolve())
            result.append('-I' + value)
        index += 1
    return result


def lvgl_build_interface(library_root, compile_commands=None):
    choices = [library_root / 'lvgl/lib/liblvgl.a',
               library_root / 'managed_components/lvgl__lvgl/lib/liblvgl.a']
    found = [path for path in choices if path.is_file()]
    if len(found) != 1:
        raise RuntimeError('Expected one native LVGL archive in the supplied build root')
    library = found[0]
    thorvg = library.with_name('liblvgl_thorvg.a')
    if not thorvg.is_file():
        raise RuntimeError('Missing matching LVGL ThorVG archive')
    make_flags = library.parent.parent / 'CMakeFiles/lvgl.dir/flags.make'
    if compile_commands is None and make_flags.is_file():
        tokens = []
        for line in make_flags.read_text().splitlines():
            if line.startswith(('CXX_INCLUDES =', 'CXX_DEFINES =')):
                tokens += shlex.split(line.split('=', 1)[1])
        return library, thorvg, include_define_flags(tokens, library_root), make_flags, {'format': 'make'}
    database = (compile_commands or library_root / 'compile_commands.json').resolve(strict=True)
    for entry in json.loads(database.read_text()):
        tokens = entry.get('arguments') or shlex.split(entry.get('command', ''))
        if not any('CMakeFiles/lvgl.dir/' in value.replace('\\', '/') for value in tokens):
            continue
        flags = include_define_flags(tokens, Path(entry['directory']))
        if not flags:
            raise RuntimeError('LVGL compile command has no recorded include/define flags')
        return library, thorvg, flags, database, {'format': 'compile_commands', 'source': entry['file']}
    raise RuntimeError('No LVGL target compile command in the supplied database')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lvgl-build', type=Path, required=True)
    parser.add_argument('--compile-commands', type=Path, help='Explicit compilation database (also validates Ninja interface)')
    args = parser.parse_args()
    library_root = args.lvgl_build.resolve(strict=True)
    library, thorvg, compiler_flags, flags_source, compiler_metadata = lvgl_build_interface(
        library_root, args.compile_commands)
    BUILD.mkdir(parents=True, exist_ok=True)
    methods = ('static void on_text_modal_changed(', 'static void begin_text_modal_edit_tracking(',
               'static bool text_modal_has_changes(')
    owner = ROOT / 'modules/ui_shared/src/ui/screens/settings/settings_page_components.cpp'
    bodies = [extract(owner, method) for method in methods]
    (BUILD / 'text-edit-methods.inc').write_text('\n'.join(bodies))
    inputs = [owner, library, thorvg, flags_source, ROOT / 'tests/user_identity_policy/test_text_events.cpp']
    before = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    native = BUILD / 'text-events-test'
    command = ['g++', '-std=c++17', '-g', '-O1', '-Wall', '-Wextra', '-Werror',
               '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-fno-pie', '-no-pie',
               *compiler_flags, '-I' + str(BUILD), str(inputs[-1]), '-Wl,--start-group',
               str(library), str(thorvg), '-Wl,--end-group', '-lfreetype', '-lpng', '-lz',
               '-ljpeg', '-lm', '-lpthread', '-o', str(native)]
    built = subprocess.run(command, capture_output=True)
    (BUILD / 'build.log').write_bytes(built.stdout + b'\n' + built.stderr)
    if built.returncode:
        raise RuntimeError('Compile failed; see build.log')
    run = subprocess.run([str(native)], capture_output=True, text=True)
    print(run.stdout, end='')
    print(run.stderr, end='')
    after = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    report = dict(native_exit=run.returncode, output=run.stdout, stderr=run.stderr,
                  stable_inputs=before == after, inputs=before, command=command,
                  native_sha256=hashlib.sha256(native.read_bytes()).hexdigest(), scope=__doc__,
                  compiler_metadata=compiler_metadata,
                  method_sha256={name: hashlib.sha256(body.encode()).hexdigest() for name, body in zip(methods, bodies)})
    (BUILD / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    assert run.returncode == 0 and not run.stderr and before == after


if __name__ == '__main__':
    main()
