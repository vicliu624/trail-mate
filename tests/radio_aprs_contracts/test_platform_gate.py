"""Configure-only platform selection tests; no backend or cross-ABI claims."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--cmake', required=True)
parser.add_argument('--generator', required=True)
parser.add_argument('--work', type=Path, required=True)
args = parser.parse_args()
source = Path(__file__).with_name('platform_gate')
cases = [('linux', 'Linux', False, True), ('windows', 'Windows', False, False),
         ('generic', 'Generic', False, False), ('esp-on-linux-host', 'Linux', True, False)]
for module in ('radio_aprs_contracts', 'core_aprs', 'radio_uvk10pro'):
    for name, system, esp, accepted in cases:
        command = [args.cmake, '-S', str(source), '-B', str(args.work / module / name),
                   '-G', args.generator, f'-DREVIEW_SYSTEM={system}', f'-DREVIEW_MODULE={module}',
                   f'-DESP_PLATFORM={"ON" if esp else "OFF"}']
        result = subprocess.run(command, text=True, capture_output=True)
        output = result.stdout + result.stderr
        if accepted:
            assert result.returncode == 0, output
        else:
            assert result.returncode != 0 and f'{module} production integration is Linux-only' in output, output
        print(f'PASS: {module} {name} selector {"accepted" if accepted else "rejected"}', flush=True)
