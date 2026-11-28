"""Collect repository includes reachable from this probe's compilation units."""
from pathlib import Path
import re


def collect_sources(root, names, fixture):
    directories = [root/'modules/core_chat/include', root/'modules/core_sys/include', fixture,
                   root/'modules/core_chat/src/infra/meshcore/crypto/ed25519']
    pending = [root/name for name in names]
    result = set()
    while pending:
        path = pending.pop().resolve()
        if not path.is_file() or not path.is_relative_to(root):
            continue
        name = path.relative_to(root).as_posix()
        if name in result:
            continue
        result.add(name)
        if path.suffix not in ('.cpp', '.c', '.h', '.hpp', '.inc'):
            continue
        for include in re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', path.read_text(encoding='utf-8'), re.MULTILINE):
            candidate = next((directory/include for directory in [path.parent, *directories]
                              if (directory/include).is_file()), None)
            if candidate:
                pending.append(candidate)
    return sorted(result)
