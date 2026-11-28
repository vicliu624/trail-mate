"""Separate OS processes verify committed custody, recipient scoping and deletion."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--probe", required=True)
parser.add_argument("--scratch", type=Path, required=True)
args = parser.parse_args()
results = []
args.scratch.mkdir(parents=True, exist_ok=True)
job = Path(tempfile.mkdtemp(prefix="run-", dir=args.scratch))
for backend in ("sqlite", "sd-record"):
    root = job / backend
    for operation in ("seed", "read", "fault", "verify-fault", "erase", "verify-erased"):
        command = [args.probe, operation, str(root), backend]
        run = subprocess.run(command, text=True, capture_output=True)
        result = {"backend": backend, "operation": operation, "exit": run.returncode,
                  "stdout": run.stdout, "stderr": run.stderr, "argv": command}
        results.append(result)
        if run.returncode:
            print(json.dumps(results, indent=2))
            raise SystemExit(run.returncode)
print(json.dumps({"cold_processes": len(results), "results": results}, indent=2))
