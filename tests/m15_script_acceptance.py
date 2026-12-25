"""Run the script simplification acceptance slices without a GUI or project execution."""

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
tests = [
    "simple_model_tests.py",
    "observable_list_tests.py",
    "model_async_tests.py",
    "minimal_project_tests.py",
]
for test in tests:
    subprocess.run([sys.executable, "-B", ROOT / "tests" / test], check=True)
print("M15 script model, collection, async service and three-file acceptance passed")
