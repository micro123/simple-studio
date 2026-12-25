"""Validate the small Python model facade without a GUI host."""

import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from simple_model import Model, action, descriptor


class Properties:
    def __init__(self):
        self.values = []

    def set(self, name, value):
        self.values.append((name, value))


class Counter(Model):
    count: int = 0
    phase: str = "Starting"

    @action
    def increment(self):
        self.count += 1


def main():
    properties = Properties()
    model = Counter(SimpleNamespace(properties=properties), None)
    model.increment()
    assert model.count == 1 and properties.values == [("count", 1)]
    info = descriptor("test.counter", Counter)
    assert [row["name"] for row in info["properties"]] == ["count", "phase"]
    assert [row["name"] for row in info["methods"]] == ["increment"]
    print("Python model fields, actions and ordinary host publication passed")


if __name__ == "__main__":
    main()
