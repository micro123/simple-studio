"""Keep each offscreen run independent of the desktop and persistent app data."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

output = Path(sys.argv[-1])
output.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=output) as data:
    env = dict(os.environ, XDG_DATA_HOME=data, XDG_CONFIG_HOME=data)
    subprocess.run(sys.argv[1:], env=env, check=True)
