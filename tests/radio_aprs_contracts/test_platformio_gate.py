"""Resolve real PlatformIO configs; Linux-only modules must be ignored by hardware environments."""
from pathlib import Path
from platformio.project.config import ProjectConfig

repo = Path(__file__).resolve().parents[2]
required = {'core_aprs', 'radio_aprs_contracts', 'radio_uvk10pro', 'ui_aprs_runtime', 'aprs_weave'}
checked = 0
for project in (repo / 'platformio.ini', repo / 'builds/pio_nrf52/platformio.ini'):
    config = ProjectConfig(str(project))
    for section in config.sections():
        if not section.startswith('env:'):
            continue
        ignored = set(config.get(section, 'lib_ignore', []))
        assert required <= ignored, f'{project}:{section}: missing {sorted(required-ignored)}'
        checked += 1
        print(f'PASS: {project.relative_to(repo)} {section}', flush=True)
assert checked > 0
print(f'Checked {checked} hardware environments')
