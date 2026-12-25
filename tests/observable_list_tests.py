from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from simple_model import ObservableList

seen = []
rows = ObservableList([{"id": 1}], seen.append)
rows.append({"id": 2})
rows[0] = {"id": 3}
del rows[1]
assert [row["id"] for row in rows] == [3]
assert [len(value) for value in seen] == [2, 2, 1]
print("ObservableList mutation publication and stable values passed")
