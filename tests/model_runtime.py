"""Import the same model implementation embedded by the Python plugin."""

import os
import sys
from pathlib import Path

lib = Path(
    os.environ.get(
        "STUDIO_LIBSIMPLE", Path(__file__).resolve().parents[2] / "libsimple"
    )
)
sys.path.insert(0, str(lib / "extras/script_python"))
import simple as simple
