"""Independent OS processes; committed rows must survive an immediate exit."""
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix="trailmate-team-cold-") as scratch:
    for mode in ("cold-write", "cold-read", "crash-write", "cold-read"):
        subprocess.run([sys.argv[1], mode, str(Path(scratch).resolve())], check=True)
print("cold process: committed history survives exit; uncommitted append rolls back")
