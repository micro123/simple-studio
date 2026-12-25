from types import SimpleNamespace
from model_runtime import simple

ObservableList = simple.ObservableList

seen = []
rows = ObservableList([{"id": 1}], seen.append, key="id")
rows.append({"id": 2})
rows[0] = {"id": 3}
del rows[1]
assert [row["id"] for row in rows] == [3]
assert [len(value) for value in seen] == [2, 2, 1]
print("ObservableList mutation publication and stable values passed")


class Records(simple.Model):
    rows = simple.ObservableList()
    total = 0


batches = []
host = SimpleNamespace(properties=SimpleNamespace(update=batches.append))
first, second = Records(host), Records(host)
with first.update():
    first.rows.extend([{"key": "a"}, {"key": "b"}])
    first.rows.move(1, 0)
    first.total = 1
    first.total = 2
assert batches == [{"rows": [{"key": "b"}, {"key": "a"}], "total": 2}]
assert not second.rows and not second.total
try:
    with first.update():
        first.total = 4
        first.rows.append({"key": "b"})
except ValueError:
    pass
else:
    raise AssertionError("duplicate accepted")
assert first.total == 2 and len(batches) == 1
assert list(first.rows) == batches[0]["rows"]
